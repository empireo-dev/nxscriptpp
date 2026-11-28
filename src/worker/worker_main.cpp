#include "worker_main.h"
#include "worker.h"
#include "job_io.h"
#include "ipc/protocol.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <streambuf>
#include <system_error>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace nxscriptpp {
namespace {

void init_ipc()
{
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 ||
        _setmode(_fileno(stdout), _O_BINARY) == -1) {
        throw std::system_error(errno, std::generic_category(), "setting worker pipes to binary mode");
    }
#endif
    std::cin.tie(nullptr);
}

std::FILE* open_ipc_output()
{
    // Keep a private copy of the master's output pipe, then redirect ordinary
    // stdout to stderr. This covers C++, C stdio, Python and native tools.
    if (std::fflush(stdout) != 0)
        throw std::system_error(errno, std::generic_category(), "flushing worker stdout");
#ifdef _WIN32
    const int handle = _dup(_fileno(stdout));
#else
    const int handle = dup(fileno(stdout));
#endif
    if (handle < 0)
        throw std::system_error(errno, std::generic_category(), "duplicating worker output pipe");
#ifdef _WIN32
    auto* output = _fdopen(handle, "wb");
#else
    auto* output = fdopen(handle, "wb");
#endif
    if (!output) {
        const int error = errno;
#ifdef _WIN32
        _close(handle);
#else
        close(handle);
#endif
        throw std::system_error(error, std::generic_category(), "opening worker output pipe");
    }
#ifdef _WIN32
    const int redirected = _dup2(_fileno(stderr), _fileno(stdout));
#else
    const int redirected = dup2(fileno(stderr), fileno(stdout));
#endif
    if (redirected < 0) {
        const int error = errno;
        std::fclose(output);
        throw std::system_error(error, std::generic_category(), "redirecting worker diagnostics");
    }
    return output;
}

// Adapt the saved pipe to the existing ostream-based protocol writer.
class IpcOutputBuffer : public std::streambuf {
public:
    IpcOutputBuffer()
        : _file(open_ipc_output(), [](std::FILE* file) { std::fclose(file); })
    {
    }

protected:
    std::streamsize xsputn(const char* data, std::streamsize size) override
    {
        return static_cast<std::streamsize>(std::fwrite(data, 1, size, _file.get()));
    }

    int_type overflow(int_type value) override
    {
        if (traits_type::eq_int_type(value, traits_type::eof()))
            return traits_type::not_eof(value);
        const auto byte = static_cast<unsigned char>(traits_type::to_char_type(value));
        return std::fputc(byte, _file.get()) == EOF ? traits_type::eof() : value;
    }

    int sync() override { return std::fflush(_file.get()); }

private:
    std::unique_ptr<std::FILE, void(*)(std::FILE*)> _file;
};

} // namespace

int worker_main()
{
    init_ipc();
    IpcOutputBuffer output_buffer;
    std::ostream output(&output_buffer);
    Worker worker;

    while (auto payload = ipc::read_message(std::cin)) {
        const auto type = ipc::get_message_type(*payload);
        if (type == ipc::MessageType::stop) {
            if (payload->size() != 1)
                throw std::runtime_error("invalid IPC stop message");
            return 0;
        }
        if (type != ipc::MessageType::job)
            throw std::runtime_error("worker expected a job or stop message");

        const auto message = ipc::decode_job(*payload);
        std::optional<ipc::Buffer> archive_payload;
        if (message.archive_payload_size) {
            archive_payload.emplace(*message.archive_payload_size);
            if (!archive_payload->empty() &&
                !std::cin.read(reinterpret_cast<char*>(archive_payload->data()), archive_payload->size()))
                throw std::runtime_error("truncated IPC archive payload");
        }
        const WorkerJob job{message.operation, message.input, message.input_root,
                            message.output_root, message.overwrite, message.script_path,
                            message.force_uncompyle6, message.failed_root,
                            message.unverified_root, message.stop_before};
        const auto started = std::chrono::steady_clock::now();
        ipc::ResultWire result{message.id, std::nullopt};
        try {
            result = execute_job(worker, job, message.id, [&](DecompileStage stage, const std::filesystem::path& path) {
                if (!path.empty()) result.output_path = path;
                ipc::write_frame(output, ipc::encode_progress_frame({message.id, stage, path}));
            }, std::move(archive_payload));
        } catch (const std::exception& error) {
            result.failure = ipc::Failure{ipc::FailureStage::processing, error.what()};
        } catch (...) {
            result.failure = ipc::Failure{ipc::FailureStage::processing, "unknown processing failure"};
        }
        result.duration_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started).count();
        ipc::write_frame(output, ipc::encode_result_frame(result));
    }
    // EOF before a new message is normal when the master closes its pipe.
    return 0;
}

} // namespace nxscriptpp
