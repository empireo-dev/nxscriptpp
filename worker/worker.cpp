#include "worker.h"
#include "ipc/protocol.h"

#include <Python.h>

static_assert(PY_MAJOR_VERSION == 2 && PY_MINOR_VERSION == 7 && PY_MICRO_VERSION == 3);

#include <chrono>
#include <istream>
#include <ostream>
#include <stdexcept>

#ifdef _WIN32
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <system_error>
#endif

namespace nxscriptpp {

Worker::Worker(std::istream& input, std::ostream& output)
    : _input(input), _output(output)
{
}

Worker::~Worker()
{
    if (_python_loaded)
        Py_Finalize();
}

void Worker::init_ipc()
{
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 ||
        _setmode(_fileno(stdout), _O_BINARY) == -1) {
        throw std::system_error(errno, std::generic_category(), "setting worker pipes to binary mode");
    }
#endif
    _input.tie(nullptr);
}

int Worker::run()
{
    while (auto payload = ipc::read_message(_input)) {
        const auto type = ipc::get_message_type(*payload);
        if (type == ipc::MessageType::stop) {
            if (payload->size() != 1)
                throw std::runtime_error("invalid IPC stop message");
            return 0;
        }
        if (type != ipc::MessageType::job)
            throw std::runtime_error("worker expected a job or stop message");

        const auto job = ipc::decode_job(*payload);
        const auto started = std::chrono::steady_clock::now();
        ipc::ResultWire result{job.id, std::nullopt};
        try {
            result = process(job);
        } catch (const std::exception& error) {
            result.failure = ipc::Failure{ipc::FailureStage::processing, error.what()};
        } catch (...) {
            result.failure = ipc::Failure{ipc::FailureStage::processing, "unknown processing failure"};
        }
        result.duration_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started).count();
        ipc::write_frame(_output, ipc::encode_result_frame(result));
    }
    // EOF before a new message is normal when the master closes its pipe.
    return 0;
}

ipc::ResultWire Worker::process(const ipc::JobWire& /*job*/)
{
    // TODO: Select the requested pipeline and lazily initialize only its tools.
    throw std::logic_error("draft: worker processing is not implemented");
}

void Worker::init_python()
{
    if (_python_loaded)
        return;
    Py_IgnoreEnvironmentFlag = 1;
    Py_NoSiteFlag = 1;
    Py_DontWriteBytecodeFlag = 1;
    // Keep signal handling with the worker process rather than the interpreter.
    Py_InitializeEx(0);

    // Python diagnostics and future decompiler output must not corrupt IPC.
    auto* diagnostics = PySys_GetObject(const_cast<char*>("stderr"));
    if (!diagnostics || PySys_SetObject(const_cast<char*>("stdout"), diagnostics) < 0 ||
        PySys_SetObject(const_cast<char*>("__stdout__"), diagnostics) < 0) {
        PyErr_Clear();
        Py_Finalize();
        throw std::runtime_error("could not redirect embedded Python stdout");
    }
    _python_loaded = true;
}

void Worker::init_pycdc()
{
    if (_pycdc_loaded)
        return;
    // TODO: Prepare the pycdc adapter, then set _pycdc_loaded.
    throw std::logic_error("draft: pycdc initialization is not implemented");
}

void Worker::init_rotor()
{
    if (_rotor_loaded)
        return;
    // TODO: Construct and retain the rotor, then set _rotor_loaded.
    throw std::logic_error("draft: rotor initialization is not implemented");
}

bool Worker::get_python_loaded() const noexcept
{
    return _python_loaded;
}

bool Worker::get_pycdc_loaded() const noexcept
{
    return _pycdc_loaded;
}

bool Worker::get_rotor_loaded() const noexcept
{
    return _rotor_loaded;
}

} // namespace nxscriptpp
