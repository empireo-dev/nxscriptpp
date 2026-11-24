#include "python_tools.h"
#include "python_resources.h"
#include "marshal.h"
#include "opcode_encode_tables.h"
#include <Python.h>
#include <marshal.h>
#include <code.h>
#include <zlib.h>
#include <array>
#include <algorithm>
#include <cstring>
#include <limits>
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

struct Instruction { unsigned opcode, argument; std::size_t end; };
struct Code {
    std::vector<Instruction> instructions;
    std::vector<std::size_t> boundaries;
};

// Stock CPython 2.7 argument categories; never run the inspected code.
constexpr bool absolute(unsigned op) { return op == 111 || op == 112 || op == 113 || op == 114 || op == 115 || op == 119; }
constexpr bool relative(unsigned op) { return op == 93 || op == 110 || op == 120 || op == 121 || op == 122 || op == 143; }
constexpr bool name(unsigned op) { return op == 90 || op == 91 || op == 95 || op == 96 || op == 97 || op == 98 || op == 101 || op == 106 || op == 108 || op == 109 || op == 116; }

Code decode(PyCodeObject* code)
{
    if (!PyString_Check(code->co_code)) throw std::runtime_error("invalid code string");
    const auto* data = reinterpret_cast<const unsigned char*>(PyString_AS_STRING(code->co_code));
    const auto size = static_cast<std::size_t>(PyString_GET_SIZE(code->co_code));
    Code result;
    for (std::size_t offset = 0; offset < size;) {
        const auto start = offset;
        unsigned prefix = 0, op, arg = 0;
        bool extended = false;
        do {
            op = data[offset++];
            if (opcode_tables::encode_direct[op] == opcode_tables::unsupported_opcode)
                throw std::runtime_error("undefined stock opcode during verification");
            arg = 0;
            if (op >= 90) {
                if (size - offset < 2) throw std::runtime_error("truncated verified operand");
                arg = prefix | data[offset] | unsigned(data[offset + 1]) << 8;
                offset += 2;
            } else if (extended) throw std::runtime_error("invalid extended operand");
            if (op == 145) {
                if (arg > 32767 || offset == size) throw std::runtime_error("invalid extended argument");
                prefix = arg << 16;
                extended = true;
            }
        } while (op == 145);
        result.boundaries.push_back(start);
        result.instructions.push_back({op, arg, offset});
    }
    result.boundaries.push_back(size);
    return result;
}

PyObject* item(PyObject* tuple, unsigned index)
{
    if (!PyTuple_Check(tuple) || index >= static_cast<std::size_t>(PyTuple_GET_SIZE(tuple)))
        throw std::runtime_error("bytecode operand indexes outside its table");
    return PyTuple_GET_ITEM(tuple, index);
}

bool equal_constant(PyObject* left, PyObject* right);
bool equal_code(PyCodeObject* left, PyCodeObject* right)
{
    if (left->co_argcount != right->co_argcount || left->co_nlocals != right->co_nlocals ||
        left->co_flags != right->co_flags ||
        !equal_constant(left->co_name, right->co_name) ||
        !equal_constant(left->co_varnames, right->co_varnames) ||
        !equal_constant(left->co_freevars, right->co_freevars) ||
        !equal_constant(left->co_cellvars, right->co_cellvars)) return false;
    // A function's docstring is observable even though no instruction loads it.
    PyObject* ld = PyTuple_GET_SIZE(left->co_consts) ? item(left->co_consts, 0) : Py_None;
    PyObject* rd = PyTuple_GET_SIZE(right->co_consts) ? item(right->co_consts, 0) : Py_None;
    const bool ldoc = PyString_Check(ld) || PyUnicode_Check(ld);
    const bool rdoc = PyString_Check(rd) || PyUnicode_Check(rd);
    if (ldoc != rdoc || (ldoc && !equal_constant(ld, rd))) return false;
    const auto a = decode(left), b = decode(right);
    if (a.instructions.size() != b.instructions.size()) return false;
    for (std::size_t i = 0; i < a.instructions.size(); ++i) {
        const auto x = a.instructions[i], y = b.instructions[i];
        if (x.opcode != y.opcode) return false;
        const auto op = x.opcode;
        if (op == 100) {
            if (!equal_constant(item(left->co_consts, x.argument), item(right->co_consts, y.argument))) return false;
        } else if (name(op)) {
            if (!equal_constant(item(left->co_names, x.argument), item(right->co_names, y.argument))) return false;
        } else if (op >= 124 && op <= 126) {
            if (!equal_constant(item(left->co_varnames, x.argument), item(right->co_varnames, y.argument))) return false;
        } else if (op >= 135 && op <= 137) {
            const auto closure = [](PyCodeObject* c, unsigned arg) {
                const auto cells = static_cast<unsigned>(PyTuple_GET_SIZE(c->co_cellvars));
                return arg < cells ? item(c->co_cellvars, arg) : item(c->co_freevars, arg - cells);
            };
            if (!equal_constant(closure(left, x.argument), closure(right, y.argument))) return false;
        } else if (absolute(op) || relative(op)) {
            const auto target = [op](const Code& c, const Instruction& instruction) {
                const auto address = std::uint64_t{instruction.argument} + (relative(op) ? instruction.end : 0);
                const auto it = std::lower_bound(c.boundaries.begin(), c.boundaries.end(), address);
                if (it == c.boundaries.end() || *it != address) throw std::runtime_error("invalid verified jump target");
                return static_cast<std::size_t>(it - c.boundaries.begin());
            };
            if (target(a, x) != target(b, y)) return false;
        } else if (x.argument != y.argument) return false;
    }
    return true;
}

bool equal_constant(PyObject* left, PyObject* right)
{
    if (Py_TYPE(left) != Py_TYPE(right)) return false;
    if (PyCode_Check(left)) return equal_code(reinterpret_cast<PyCodeObject*>(left), reinterpret_cast<PyCodeObject*>(right));
    if (PyTuple_Check(left)) {
        const auto size = PyTuple_GET_SIZE(left);
        if (size != PyTuple_GET_SIZE(right)) return false;
        for (Py_ssize_t i = 0; i < size; ++i)
            if (!equal_constant(PyTuple_GET_ITEM(left, i), PyTuple_GET_ITEM(right, i))) return false;
        return true;
    }
    if (PyFloat_Check(left)) {
        const double a = PyFloat_AS_DOUBLE(left), b = PyFloat_AS_DOUBLE(right);
        return std::memcmp(&a, &b, sizeof(double)) == 0;
    }
    if (PyComplex_Check(left)) {
        const auto a = PyComplex_AsCComplex(left), b = PyComplex_AsCComplex(right);
        return std::memcmp(&a.real, &b.real, sizeof(double)) == 0 &&
               std::memcmp(&a.imag, &b.imag, sizeof(double)) == 0;
    }
    const int result = PyObject_RichCompareBool(left, right, Py_EQ);
    if (result < 0) python_error("comparing constants");
    return result != 0;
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

bool PythonTools::verify(std::span<const std::uint8_t> original, std::span<const std::uint8_t> source)
{
    auto left = load(original);
    auto* code = reinterpret_cast<PyCodeObject*>(left.get());
    const char* filename = PyString_AsString(code->co_filename);
    if (!filename) python_error("reading verification filename");
    const auto rebuilt = compile(source, filename);
    auto right = load(rebuilt);
    return equal_code(code, reinterpret_cast<PyCodeObject*>(right.get()));
}

std::vector<std::uint8_t> PythonTools::decompile(std::span<const std::uint8_t> original)
{
    auto function = checked(PyObject_GetAttrString(_state->module.get(), "fallback_source"), "finding fallback decompiler");
    auto input = string(original);
    auto result = checked(PyObject_CallFunctionObjArgs(function.get(), input.get(), nullptr), "uncompyle6 decompilation");
    return bytes(result.get());
}
} // namespace nxscriptpp
