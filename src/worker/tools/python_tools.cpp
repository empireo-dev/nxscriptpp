#include "python_tools.h"
#include "literal_compaction.h"
#include "python_resources.h"
#include "marshal.h"
#include <Python.h>
#include <marshal.h>
#include <code.h>
#include <zlib.h>
#include <stdexcept>
#include <utility>

namespace nxscriptpp {
namespace {
struct Release { void operator()(PyObject* object) const { Py_XDECREF(object); } };
using Object = std::unique_ptr<PyObject, Release>;

[[noreturn]] void python_error(const char* stage)
{
    PyObject *type = nullptr, *value = nullptr, *traceback = nullptr;
    PyErr_Fetch(&type, &value, &traceback);
    PyErr_NormalizeException(&type, &value, &traceback);
    Object t(type), v(value), tb(traceback);
    Object message(value ? PyObject_Str(value) : nullptr);
    const char* text = message ? PyString_AsString(message.get()) : nullptr;
    const std::string detail = text ? text : "unknown Python error";
    PyErr_Clear();
    throw std::runtime_error(std::string(stage) + ": " + detail);
}

Object checked(PyObject* object, const char* stage)
{
    if (!object) python_error(stage);
    return Object(object);
}

Object string(std::span<const std::uint8_t> data)
{
    if (data.size() > static_cast<std::size_t>(PY_SSIZE_T_MAX))
        throw std::runtime_error("Python input too large");
    return checked(PyString_FromStringAndSize(reinterpret_cast<const char*>(data.data()),
                   static_cast<Py_ssize_t>(data.size())), "creating Python bytes");
}

std::vector<std::uint8_t> bytes(PyObject* object)
{
    if (!PyString_Check(object)) throw std::runtime_error("Python tool did not return bytes");
    const auto* start = reinterpret_cast<const std::uint8_t*>(PyString_AS_STRING(object));
    return {start, start + PyString_GET_SIZE(object)};
}

Object load(std::span<const std::uint8_t> payload)
{
    marshal::MarshalCode validation(payload); // Bounds/structure before native unmarshalling.
    auto object = checked(PyMarshal_ReadObjectFromString(
        reinterpret_cast<char*>(const_cast<std::uint8_t*>(payload.data())),
        static_cast<Py_ssize_t>(payload.size())), "loading bytecode");
    if (!PyCode_Check(object.get())) throw std::runtime_error("expected a code object");
    return object;
}

} // namespace

struct PythonTools::State {
    Object module;
};

PythonTools::PythonTools() : _state(std::make_unique<State>())
{
    std::vector<std::uint8_t> raw(python_resources::raw_size);
    uLongf size = static_cast<uLongf>(raw.size());
    if (uncompress(raw.data(), &size, python_resources::data, sizeof(python_resources::data)) != Z_OK || size != raw.size())
        throw std::runtime_error("corrupt embedded Python resources");
    auto sources = checked(PyDict_New(), "creating embedded modules");
    std::size_t offset = 0;
    const auto integer = [&]() {
        if (raw.size() - offset < 4) throw std::runtime_error("truncated embedded module");
        std::uint32_t value = 0;
        for (unsigned i = 0; i < 4; ++i) value |= std::uint32_t{raw[offset++]} << (8 * i);
        return value;
    };
    while (offset < raw.size()) {
        const auto name_size = integer(), source_size = integer(), package = integer();
        if (name_size > raw.size() - offset) throw std::runtime_error("invalid embedded module name");
        const std::string name(reinterpret_cast<char*>(raw.data() + offset), name_size);
        offset += name_size;
        if (source_size > raw.size() - offset) throw std::runtime_error("invalid embedded module source");
        auto source = string(std::span(raw).subspan(offset, source_size)); offset += source_size;
        auto value = checked(Py_BuildValue("(Oi)", source.get(), package), "creating embedded module entry");
        if (PyDict_SetItemString(sources.get(), name.c_str(), value.get()) < 0) python_error("registering embedded module");
    }
    PyObject* globals = PyModule_GetDict(PyImport_AddModule("__main__"));
    if (!globals || PyDict_SetItemString(globals, "_embedded_sources", sources.get()) < 0) python_error("installing embedded modules");
    auto bootstrap = checked(PyRun_String(python_resources::bootstrap, Py_file_input, globals, globals), "initializing embedded imports");
    _state->module = checked(PyImport_ImportModule("nxscriptpp_runtime"), "loading Python tools");
}
PythonTools::~PythonTools() = default;

std::vector<std::uint8_t> PythonTools::compile(std::span<const std::uint8_t> source, const std::string& filename)
{
    if (filename.find('\0') != std::string::npos) throw std::runtime_error("NUL in compilation filename");
    auto function = checked(PyObject_GetAttrString(_state->module.get(), "compile_source"), "finding compiler");
    auto input = string(source);
    auto result = checked(PyObject_CallFunction(function.get(), const_cast<char*>("Os"), input.get(), filename.c_str()), "compiling source");
    return bytes(result.get());
}

VerificationResult PythonTools::verify(std::span<const std::uint8_t> original, std::span<const std::uint8_t> source,
                                      VerificationMiss* miss)
{
    auto left = load(original);
    auto* code = reinterpret_cast<PyCodeObject*>(left.get());
    const char* filename = PyString_AsString(code->co_filename);
    if (!filename) python_error("reading verification filename");
    const auto rebuilt = compile(source, filename);
    auto right = load(rebuilt);
    return verify_code_objects(left.get(), right.get(), miss);
}

std::vector<std::uint8_t> PythonTools::decompile(std::span<const std::uint8_t> original,
                                               VerificationStage* accepted_stage)
{
    auto function = checked(PyObject_GetAttrString(_state->module.get(), "fallback_source"), "finding fallback decompiler");
    auto input = load(original);
    const auto candidate = [&](PyObject* code) {
        auto result = checked(PyObject_CallFunctionObjArgs(function.get(), code, nullptr), "uncompyle6 decompilation");
        return bytes(result.get());
    };
    std::string compact_failure;
    bool ordinary_attempted = false;
    try {
        LiteralCompaction compact(input.get());
        const bool reduced = compact.get_changed();
        auto source = candidate(compact.get_code());
        if (reduced) {
            const auto restored = compact.restore(std::string(source.begin(), source.end()));
            source.assign(restored.begin(), restored.end());
        }
        ordinary_attempted = !reduced;
        const auto verification = verify(original, source);
        if (verification) {
            if (accepted_stage) *accepted_stage = verification.stage;
            return source;
        }
        if (!reduced)
            throw VerificationRejected(std::string("uncompyle6 verification rejected: ") + verification.reason, std::move(source));
        compact_failure = verification.reason;
    } catch (const std::exception& error) {
        if (ordinary_attempted) throw;
        compact_failure = error.what();
    }
    // Compaction/rendering/verification can fail independently of the ordinary
    // route. Always compare candidates against the untouched original payload.
    auto source = candidate(input.get());
    const auto verification = verify(original, source);
    if (!verification)
        throw VerificationRejected(std::string("uncompyle6 verification rejected: ") + verification.reason +
            "; compact candidate: " + compact_failure + "; investigate this file", std::move(source));
    if (accepted_stage) *accepted_stage = verification.stage;
    return source;
}
} // namespace nxscriptpp
