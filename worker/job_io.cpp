#include "job_io.h"
#include "worker.h"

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

void write_file(const fs::path& root, const WorkerResult& result, bool overwrite, std::uint64_t id)
{
    const auto base = fs::weakly_canonical(root);
    const auto target = fs::weakly_canonical(base / result.path);
    if (result.path.empty() || result.path.is_absolute() ||
        std::mismatch(base.begin(), base.end(), target.begin(), target.end()).first != base.end() ||
        target == base)
        throw std::runtime_error("output path escapes its root");
    if (!overwrite && fs::exists(target)) {
        if (!fs::is_regular_file(target)) throw std::runtime_error("output is not a file");
        return;
    }
    fs::create_directories(target.parent_path());
    auto temporary = target;
    temporary += ".nxscriptpp-" + std::to_string(id) + ".tmp";
    for (unsigned counter = 1; fs::exists(temporary); ++counter) {
        temporary = target;
        temporary += ".nxscriptpp-" + std::to_string(id) + "-" + std::to_string(counter) + ".tmp";
    }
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
            fs::remove(temporary);
        }
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
}
} // namespace

void execute_job(Worker& worker, const WorkerJob& job, std::uint64_t id, const DecompileProgress& progress)
{
    auto data = read_file(job.input);
    const auto relative = job.input.lexically_relative(job.input_root);
    WorkerResult result;
    switch (job.operation) {
    case Operation::decrypt: result = worker.decrypt(std::move(data), relative.parent_path()); break;
    case Operation::encrypt: result = worker.encrypt(std::move(data), relative, job.script_path); break;
    case Operation::deobfuscate:
        result = worker.deobfuscate(std::move(data));
        result.path = relative;
        break;
    case Operation::obfuscate:
        result = worker.obfuscate(std::move(data));
        result.path = relative;
        break;
    case Operation::decompile:
        result = worker.decompile(std::move(data), job.force_uncompyle6, progress);
        result.path = relative;
        result.path.replace_extension(".py");
        break;
    case Operation::compile: result = worker.compile(std::move(data), job.script_path.value_or(relative)); break;
    case Operation::unpack: result = worker.unpack(std::move(data), relative.parent_path()); break;
    case Operation::pack: result = worker.pack(std::move(data), relative, job.script_path); break;
    }
    if (result.error) throw std::runtime_error(*result.error);
    // Pack/unpack intermediate artifact handling will be added with those flows.
    write_file(job.output_root, result, job.overwrite, id);
}
} // namespace nxscriptpp
