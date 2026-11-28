#include "job_io.h"
#include "worker.h"
#include "tools/python_tools.h"
#include "tools/marshal.h"
#include "keys.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace nxscriptpp {
namespace {
namespace fs = std::filesystem;

Buffer read_file(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("cannot open input file");
    const auto size = input.tellg();
    if (size < 0 || size > 128 * 1024 * 1024)
        throw std::runtime_error("input exceeds 128 MiB or cannot be sized");
    Buffer data(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())))
        throw std::runtime_error("cannot read input file");
    return data;
}

bool write_file(const fs::path& root, const WorkerResult& result, bool overwrite, std::uint64_t id)
{
    const auto base = fs::weakly_canonical(root);
    const auto target = fs::weakly_canonical(base / result.path);
    if (result.path.empty() || result.path.is_absolute() ||
        std::mismatch(base.begin(), base.end(), target.begin(), target.end()).first != base.end() ||
        target == base)
        throw std::runtime_error("output path escapes its root");
    if (!overwrite && fs::exists(target)) {
        if (!fs::is_regular_file(target)) throw std::runtime_error("output is not a file");
        return false;
    }
    fs::create_directories(target.parent_path());
    auto temporary = target;
    temporary += ".nxscriptpp-" + std::to_string(id) + ".tmp";
    for (unsigned counter = 1; fs::exists(temporary); ++counter) {
        temporary = target;
        temporary += ".nxscriptpp-" + std::to_string(id) + "-" + std::to_string(counter) + ".tmp";
    }
    bool published = true;
    try {
        std::ofstream output(temporary, std::ios::binary | std::ios::out | std::ios::noreplace);
        if (!output) throw std::runtime_error("cannot create temporary output");
        output.write(reinterpret_cast<const char*>(result.data.data()),
                     static_cast<std::streamsize>(result.data.size()));
        output.close();
        if (!output) throw std::runtime_error("cannot write output file");
        if (overwrite) {
#ifdef _WIN32
            if (!MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
                throw std::system_error(GetLastError(), std::system_category(), "publishing output");
#else
            fs::rename(temporary, target);
#endif
        } else {
            std::error_code error;
            fs::create_hard_link(temporary, target, error);
            if (error && (error != std::errc::file_exists || !fs::is_regular_file(target)))
                throw fs::filesystem_error("publishing output", temporary, target, error);
            published = !error;
            fs::remove(temporary);
        }
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
    return published;
}

bool is_archive_script(const Buffer& data)
{
    if (data.size() >= 2 && std::ranges::any_of(keys::wrapped_markers, [&](const auto& marker) {
        return data[0] == marker[0] && data[1] == marker[1];
    })) return true;
    if (data.empty() || data.front() != 'c') return false;

    // Some archives include a bare marshal script alongside wrapped entries.
    try {
        const marshal::MarshalCode candidate(data);
        return true;
    } catch (const std::runtime_error&) {
        return false;
    }
}
} // namespace

ipc::ResultWire execute_job(Worker& worker, const WorkerJob& job, std::uint64_t id,
                           const DecompileProgress& progress, std::optional<ipc::Buffer> archive_payload)
{
    ipc::ResultWire report{id, std::nullopt};
    ProcessingStage current = ProcessingStage::read;
    const auto relative = job.input.lexically_relative(job.input_root);
    const auto update = [&](ProcessingStage stage, const fs::path& path) {
        current = stage;
        if (!path.empty()) report.output_path = path;
        if (progress) progress(stage, path);
    };
    try {
        update(ProcessingStage::read, {});
        auto data = archive_payload ? std::move(*archive_payload) : read_file(job.input);
        if (archive_payload && !is_archive_script(data)) {
            report.skipped = true;
            return report;
        }
        WorkerResult result;
        switch (job.operation) {
        case Operation::decrypt:
            update(ProcessingStage::decrypt, {});
            result = worker.decrypt(std::move(data), relative.parent_path()); break;
        case Operation::encrypt:
            update(ProcessingStage::encrypt, {});
            result = worker.encrypt(std::move(data), relative, job.script_path); break;
        case Operation::deobfuscate:
            update(ProcessingStage::deobfuscate, relative);
            result = worker.deobfuscate(std::move(data)); result.path = relative; break;
        case Operation::obfuscate:
            update(ProcessingStage::obfuscate, relative);
            result = worker.obfuscate(std::move(data)); result.path = relative; break;
        case Operation::decompile:
            current = ProcessingStage::pycdc;
            report.output_path = relative; report.output_path.replace_extension(".py");
            result = worker.decompile(std::move(data), job.force_uncompyle6, update);
            result.path = report.output_path;
            break;
        case Operation::compile:
            report.output_path = relative; report.output_path.replace_extension(".pyc");
            update(ProcessingStage::compile, report.output_path);
            result = worker.compile(std::move(data), job.script_path.value_or(relative)); break;
        case Operation::unpack:
            result = worker.unpack(std::move(data), archive_payload ? fs::path{} : relative.parent_path(), job.force_uncompyle6,
                                   update, job.stop_before); break;
        case Operation::pack:
            report.output_path = relative;
            result = worker.pack(std::move(data), relative, job.script_path, update, job.stop_before); break;
        }
        if (!result.path.empty()) report.output_path = result.path;
        if (result.error) {
            if (result.stage != ProcessingStage::complete) current = result.stage;
            report.failure = ipc::Failure{ipc::FailureStage::processing, *result.error,
                                          current, result.failure_kind};
            if (result.artifact != ArtifactKind::none) {
                const auto& root = result.failure_kind == FailureKind::unverified
                                 ? job.unverified_root : job.failed_root;
                if (root.empty()) throw std::runtime_error("failure artifact root was not assigned");
                result.path.replace_extension(result.artifact == ArtifactKind::unverified_source ? ".py" : ".pyc");
                try {
                    current = ProcessingStage::write;
                    const auto original = result.path;
                    // Distinct encrypted entries can carry the same script path.
                    // Retain every diagnostic instead of silently skipping one.
                    for (unsigned counter = 0; !write_file(root, result, false, id); ++counter) {
                        result.path = original.parent_path() /
                            (original.stem().string() + "-" + std::to_string(id) +
                             (counter ? "-" + std::to_string(counter) : "") + original.extension().string());
                    }
                    report.artifact_path = (root / result.path).lexically_relative(fs::absolute(job.output_root));
                } catch (const std::exception& error) {
                    report.failure->message += "; saving artifact: " + std::string(error.what());
                }
            }
            return report;
        }
        update(ProcessingStage::write, report.output_path);
        report.skipped = !write_file(job.output_root, result, job.overwrite, id);
        if (!report.skipped) report.decompilation = result.decompilation;
    } catch (const VerificationRejected& error) {
        report.failure = ipc::Failure{ipc::FailureStage::processing, error.what(), ProcessingStage::verify_uncompyle6};
    } catch (const std::exception& error) {
        report.failure = ipc::Failure{ipc::FailureStage::processing, error.what(), current};
    }
    return report;
}
} // namespace nxscriptpp
