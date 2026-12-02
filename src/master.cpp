#include "master.h"
#include "archive/archive_input.h"
#include "encrypted_script.h"
#include "ipc/protocol.h"
#include "run_observer.h"

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/redirect_error.hpp>
#include <boost/asio/write.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/asio/detached.hpp>

#include <boost/asio/readable_pipe.hpp>
#include <boost/asio/writable_pipe.hpp>
#include <boost/process/v2/ext/exe.hpp>
#include <boost/process/v2/pid.hpp>
#include <boost/process/v2/process.hpp>
#include <boost/process/v2/stdio.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <iostream>

namespace nxscriptpp {

struct Master::WorkerSlot {
    std::size_t id;
    boost::asio::writable_pipe input;
    boost::asio::readable_pipe output;
    std::shared_ptr<boost::asio::readable_pipe> diagnostics;
    boost::process::v2::process child;
    std::optional<std::uint64_t> current_job;
    DecompileStage stage = DecompileStage::complete;
    std::filesystem::path resolved_path;

    WorkerSlot(boost::asio::io_context& context, std::size_t worker_id,
               const std::filesystem::path& executable)
        : id(worker_id), input(context), output(context),
          diagnostics(std::make_shared<boost::asio::readable_pipe>(context)),
          child(context, executable, {worker_mode_argument},
                boost::process::v2::process_stdio{input, output, *diagnostics})
    {
    }
};

Master::Master(Options options, std::size_t max_core_count)
    : _options(std::move(options)), _max_core_count(max_core_count)
{
    if (_options.operation == Operation::unpack &&
        (_options.install || (is_npk(_options.input) && std::filesystem::is_regular_file(_options.input)))) {
        auto archives = _options.install ? find_script_archives(*_options.install)
                                         : std::vector{_options.input};
        archives.insert(archives.end(), _options.additional_inputs.begin(), _options.additional_inputs.end());
        _archive = std::make_unique<ArchiveInput>(std::move(archives));
        _jobs.reserve(_archive->size());
        const auto install_root = _options.install ? std::filesystem::absolute(*_options.install).lexically_normal()
                                                   : std::filesystem::path{};
        for (std::size_t i = 0; i < _archive->size(); ++i) {
            auto label = _archive->label(i).lexically_normal();
            auto root = _options.install ? install_root : label.parent_path().parent_path();
            _jobs.push_back(JobItem{.id = i, .path = std::move(label), .input_root = std::move(root)});
        }
        if (!_jobs.empty()) _archive_reader = std::make_unique<boost::asio::thread_pool>(1);
        _statistics = RunStatistics(_jobs.size());
        return;
    }

    std::string extension;
    switch (_options.operation.value()) {
    case Operation::decrypt:
    case Operation::unpack:
        extension = encrypted_script_extension;
        break;
    case Operation::decompile:
    case Operation::deobfuscate:
    case Operation::encrypt:
    case Operation::obfuscate:
        extension = ".pyc";
        break;
    case Operation::compile:
    case Operation::pack:
        extension = ".py";
        break;
    }

    std::uint64_t next_id = 0;
    const auto add_job = [&](const std::filesystem::directory_entry& entry,
                             const std::filesystem::path& root) {
        if (!entry.is_regular_file())
            return;

        auto suffix = entry.path().extension().string();
        std::transform(suffix.begin(), suffix.end(), suffix.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        if (suffix == extension)
            _jobs.push_back(JobItem{next_id++, entry.path(), false, {}, root});
    };

    const auto add_input = [&](const std::filesystem::path& path) {
        const std::filesystem::directory_entry input{std::filesystem::absolute(path)};
        if (input.is_regular_file()) {
            add_job(input, input.path().parent_path());
        } else {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(input.path()))
                add_job(entry, input.path());
        }
    };
    add_input(_options.input);
    for (const auto& extra : _options.additional_inputs) add_input(extra);

    _statistics = RunStatistics(_jobs.size());
}

const std::vector<JobItem>& Master::get_jobs() const noexcept {
    return _jobs;
}

void Master::set_job_script_path(std::size_t index, std::filesystem::path path)
{
    if (_run_started)
        throw std::logic_error("cannot change a script path after dispatch has started");
    _jobs.at(index).script_path = std::move(path);
}

std::size_t Master::get_max_core_count() const noexcept
{
    return _max_core_count;
}

std::size_t Master::get_core_count() const noexcept
{
    return _workers.size();
}

Master::~Master()
{
    // Empty reserved trees need not clutter successful runs. Nonempty trees stay.
    std::error_code ignored;
    if (!_failed_root.empty()) std::filesystem::remove(_failed_root, ignored);
    if (!_unverified_root.empty()) std::filesystem::remove(_unverified_root, ignored);
}

void Master::init_workers(std::size_t count)
{
    if (_run_started)
        throw std::logic_error("cannot initialize workers after dispatch has started");
    _workers_initialized = false;
    const auto target = std::min(count, _max_core_count);
    if (_workers.size() < target) {
        const auto executable = boost::process::v2::ext::exe(boost::process::v2::current_pid());
        while (_workers.size() < target) {
            _workers.push_back(std::make_unique<WorkerSlot>(
                _io_context, _workers.size(), executable));
        }
    }
    _workers_initialized = !_workers.empty();
    _statistics.set_worker_count(_workers.size());
}

const std::vector<ipc::ResultWire>& Master::get_results() const noexcept
{
    return _results;
}

const RunStatistics& Master::get_statistics() const noexcept { return _statistics; }

void Master::record_result(ipc::ResultWire result, std::optional<std::size_t> worker)
{
    _statistics.complete(worker, _jobs.at(result.id).path, result);
    _results.push_back(std::move(result));
    if (_observer) _observer->completed(_statistics, worker, _results.back().failure.has_value());
}

boost::asio::awaitable<void> Master::drain_diagnostics(
    std::shared_ptr<boost::asio::readable_pipe> pipe, std::size_t worker)
{
    std::array<char, 4096> buffer;
    for (;;) {
        boost::system::error_code error;
        const auto size = co_await pipe->async_read_some(boost::asio::buffer(buffer),
            boost::asio::redirect_error(boost::asio::use_awaitable, error));
        if (size) {
            if (_observer) _observer->diagnostic(worker, std::string_view(buffer.data(), size));
            else std::cerr.write(buffer.data(), static_cast<std::streamsize>(size));
        }
        if (error) break;
    }
}

boost::asio::awaitable<void> Master::dispatch_worker(WorkerSlot& worker)
{
    namespace asio = boost::asio;
    asio::co_spawn(_io_context, drain_diagnostics(worker.diagnostics, worker.id), asio::detached);
    const auto output_root = std::filesystem::absolute(_options.output);

    while (_next_job < _jobs.size()) {
        auto& job = _jobs[_next_job++];
        worker.current_job = job.id;
        worker.resolved_path.clear();
        if (_options.operation != Operation::unpack && _options.operation != Operation::decrypt &&
            _options.operation != Operation::encrypt) {
            worker.resolved_path = job.path.lexically_relative(job.input_root);
            if (_options.operation == Operation::compile) worker.resolved_path.replace_extension(".pyc");
            if (_options.operation == Operation::decompile) worker.resolved_path.replace_extension(".py");
        }
        const auto input_path = job.path.lexically_relative(job.input_root);
        _statistics.begin_job(worker.id, job.id, input_path, worker.resolved_path);
        std::optional<ipc::Buffer> archive_payload;
        if (_archive) {
            try {
                archive_payload = co_await asio::co_spawn(*_archive_reader,
                    [this, id = job.id]() -> asio::awaitable<ipc::Buffer> {
                        co_return _archive->read(id);
                    }, asio::use_awaitable);
            } catch (const std::exception& error) {
                record_result(ipc::ResultWire{job.id,
                    ipc::Failure{ipc::FailureStage::processing, error.what(), ProcessingStage::read}}, worker.id);
                worker.current_job.reset();
                continue;
            }
        }
        std::optional<ipc::Failure> crashed_failure;
        for (;;) {
            worker.stage = DecompileStage::complete;
            std::string communication_error;
            try {
                const ipc::JobWire request{job.id, _options.operation.value(),
                    job.path, job.input_root, output_root,
                    _options.overwrite, job.script_path ? job.script_path : _options.script_path,
                    job.force_uncompyle6,
                    _failed_root, _unverified_root, job.stop_before,
                    archive_payload ? std::optional{static_cast<std::uint32_t>(archive_payload->size())}
                                    : std::nullopt};
                const auto frame = ipc::encode_job_frame(request);
                co_await asio::async_write(worker.input, asio::buffer(frame), asio::use_awaitable);
                if (archive_payload && !archive_payload->empty())
                    co_await asio::async_write(worker.input, asio::buffer(*archive_payload), asio::use_awaitable);
                for (;;) {
                    ipc::FrameHeader header;
                    co_await asio::async_read(worker.output, asio::buffer(header), asio::use_awaitable);
                    ipc::Buffer payload(ipc::decode_frame_size(header));
                    co_await asio::async_read(worker.output, asio::buffer(payload), asio::use_awaitable);
                    if (ipc::get_message_type(payload) == ipc::MessageType::progress) {
                        const auto update = ipc::decode_progress(payload);
                        if (update.id != job.id)
                            throw std::runtime_error("worker returned an unexpected progress job ID");
                        worker.stage = update.stage;
                        if (!update.output_path.empty()) worker.resolved_path = update.output_path;
                        auto display = update.output_path;
                        if (update.stage != ProcessingStage::write) {
                            if (_options.operation == Operation::unpack && !_archive && !display.empty() &&
                                !input_path.parent_path().empty()) {
                                // Loose encrypted inputs keep their containing folder in the output tree.
                                display = display.lexically_relative(input_path.parent_path());
                            } else if (_options.operation == Operation::decompile) {
                                display = worker.resolved_path;
                            }
                        }
                        _statistics.update_progress(worker.id, update.stage, update.output_path, display);
                        continue;
                    }
                    auto result = ipc::decode_result(payload);
                    if (result.id != job.id)
                        throw std::runtime_error("worker returned an unexpected job ID");
                    if (crashed_failure) {
                        if (result.failure && result.artifact_path.empty())
                            crashed_failure->message += "; recovering artifact: " + result.failure->message;
                        result.failure = *crashed_failure;
                    }
                    record_result(std::move(result), worker.id);
                    worker.current_job.reset();
                    break;
                }
            } catch (const std::exception& error) {
                communication_error = error.what();
            }
            if (communication_error.empty()) break;

            const auto stage = worker.stage;
            const bool fast_stage = stage == ProcessingStage::pycdc || stage == ProcessingStage::verify_pycdc;
            const bool fallback_retry = fast_stage &&
                (_options.operation == Operation::decompile || _options.operation == Operation::unpack) &&
                !job.force_uncompyle6 && !job.stop_before;
            const bool recoverable_checkpoint =
                (_options.operation == Operation::unpack &&
                 (stage == ProcessingStage::deobfuscate || fast_stage || stage == ProcessingStage::uncompyle6 ||
                  stage == ProcessingStage::verify_uncompyle6)) ||
                (_options.operation == Operation::pack &&
                 (stage == ProcessingStage::obfuscate || stage == ProcessingStage::encrypt));
            const bool artifact_retry = !fallback_retry && recoverable_checkpoint && !job.stop_before;
            const bool retry = fallback_retry || artifact_retry;
            // A dead process cannot report its own crash: EOF/broken IPC alerts us.
            boost::system::error_code ignored;
            worker.input.close(ignored);
            worker.output.close(ignored);
            worker.child.terminate(ignored);
            co_await worker.child.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
            if (fallback_retry) {
                job.force_uncompyle6 = true;
            } else if (artifact_retry) {
                job.stop_before = stage;
                crashed_failure = ipc::Failure{ipc::FailureStage::communication,
                    communication_error, stage, FailureKind::failed};
            } else {
                record_result(ipc::ResultWire{job.id,
                    ipc::Failure{ipc::FailureStage::communication, communication_error, stage},
                    0, worker.resolved_path}, worker.id);
                worker.current_job.reset();
            }
            // Replace the process, keeping the same logical worker slot and cap.
            worker.input = asio::writable_pipe(_io_context);
            worker.output = asio::readable_pipe(_io_context);
            worker.diagnostics = std::make_shared<asio::readable_pipe>(_io_context);
            const auto executable = boost::process::v2::ext::exe(boost::process::v2::current_pid());
            worker.child = boost::process::v2::process(_io_context, executable,
                {worker_mode_argument}, boost::process::v2::process_stdio{
                    worker.input, worker.output, *worker.diagnostics});
            asio::co_spawn(_io_context, drain_diagnostics(worker.diagnostics, worker.id), asio::detached);
            _statistics.record_restart(worker.id);
            if (!retry) break;
        }
    }

    const auto stop = ipc::encode_stop_frame();
    co_await asio::async_write(worker.input, asio::buffer(stop), asio::use_awaitable);
    worker.input.close();
    const auto exit_code = co_await worker.child.async_wait(asio::use_awaitable);
    worker.output.close();
    if (exit_code != 0)
        throw std::runtime_error("worker exited with status " + std::to_string(exit_code));
}

void Master::run(RunObserver* observer)
{
    if (_jobs.empty()) {
        _statistics.start();
        _statistics.finish();
        if (observer) { observer->start(_io_context, _statistics); observer->stop(); observer->finish(_statistics); }
        return;
    }
    if (!_workers_initialized)
        throw std::logic_error("workers must be initialized before running jobs");
    if (_run_started)
        throw std::logic_error("master dispatch has already started");
    _run_started = true;
    const auto output = std::filesystem::absolute(_options.output);
    std::filesystem::create_directories(output);
    const auto reserve = [&](const char* name) {
        for (std::size_t count = 0;; ++count) {
            const auto candidate = output / (std::string(name) + (count ? "_" + std::to_string(count) : ""));
            std::error_code error;
            if (std::filesystem::create_directory(candidate, error)) return candidate;
            if (error && std::filesystem::symlink_status(candidate).type() == std::filesystem::file_type::not_found)
                throw std::filesystem::filesystem_error("reserving artifact tree", candidate, error);
        }
    };
    if (_options.operation == Operation::pack || _options.operation == Operation::unpack)
        _failed_root = reserve("_failed");
    if (_options.operation == Operation::decompile || _options.operation == Operation::unpack)
        _unverified_root = reserve("_unverified");
    _results.reserve(_jobs.size());
    _statistics.start();
    _observer = observer;
    if (_observer) _observer->start(_io_context, _statistics);

    std::exception_ptr first_worker_error;
    auto active_workers = _workers.size();
    // All queue and result updates happen on this single Asio event-loop thread.
    for (const auto& slot : _workers) {
        auto* worker = slot.get();
        boost::asio::co_spawn(_io_context, dispatch_worker(*worker),
            [this, worker, &first_worker_error, &active_workers](std::exception_ptr error) {
                if (error) {
                    if (!first_worker_error)
                        first_worker_error = error;
                    std::string message = "unknown worker communication failure";
                    try {
                        std::rethrow_exception(error);
                    } catch (const std::exception& failure) {
                        message = failure.what();
                    } catch (...) {
                    }
                    if (worker->current_job) {
                        record_result(ipc::ResultWire{*worker->current_job,
                            ipc::Failure{ipc::FailureStage::communication, message, worker->stage},
                            0, worker->resolved_path}, worker->id);
                        worker->current_job.reset();
                    }
                    boost::system::error_code ignored;
                    worker->input.close(ignored);
                    worker->output.close(ignored);
                    worker->child.terminate(ignored);
                    // Recovery itself failed; this slot cannot continue.
                }
                if (--active_workers == 0 && _observer) _observer->stop();
            });
    }
    _io_context.run();

    // If every worker stopped, account for jobs that could not be dispatched.
    while (_next_job < _jobs.size()) {
        record_result(ipc::ResultWire{_jobs[_next_job++].id,
            ipc::Failure{ipc::FailureStage::communication, "no workers available"}}, std::nullopt);
    }
    _statistics.finish();
    if (_observer) _observer->finish(_statistics);
    _observer = nullptr;
    if (first_worker_error)
        std::rethrow_exception(first_worker_error);
}

} // namespace nxscriptpp
