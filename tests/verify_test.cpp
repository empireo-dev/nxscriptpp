#include "worker/tools/verify.h"
#include <Python.h>
#include <code.h>

#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
using Status = nxscriptpp::VerificationStatus;
using Stage = nxscriptpp::VerificationStage;
struct Release { void operator()(PyObject* object) const { Py_XDECREF(object); } };
using Object = std::unique_ptr<PyObject, Release>;
Object checked(PyObject* object)
{
    if (!object) { PyErr_Print(); throw std::runtime_error("test fixture construction failed"); }
    return Object(object);
}
void require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

Object clone(PyObject* original, const Bytes& bytes, PyObject* constants = nullptr)
{
    auto* code = reinterpret_cast<PyCodeObject*>(original);
    auto data = checked(PyString_FromStringAndSize(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    return checked(reinterpret_cast<PyObject*>(PyCode_New(code->co_argcount, code->co_nlocals,
        code->co_stacksize, code->co_flags, data.get(), constants ? constants : code->co_consts,
        code->co_names, code->co_varnames, code->co_freevars, code->co_cellvars, code->co_filename,
        code->co_name, code->co_firstlineno, code->co_lnotab)));
}

Object module(const Bytes& bytes)
{
    auto base = checked(Py_CompileString("condition = 1\nother = 2\n", "fixture.py", Py_file_input));
    // Constants: 1, 2, None. Names: condition, other.
    return clone(base.get(), bytes);
}

Bytes raw(PyObject* object)
{
    auto* code = reinterpret_cast<PyCodeObject*>(object);
    const auto* start = reinterpret_cast<const std::uint8_t*>(PyString_AS_STRING(code->co_code));
    return {start, start + PyString_GET_SIZE(code->co_code)};
}

void expect(PyObject* a, PyObject* b, Stage stage)
{
    const auto result = nxscriptpp::verify_code_objects(a, b);
    require(result.status == Status::same && result.stage == stage, result.reason);
    const auto reverse = nxscriptpp::verify_code_objects(b, a);
    require(reverse.status == Status::same && reverse.stage == stage, "asymmetric positive comparison");
}
void reject(PyObject* a, PyObject* b)
{
    require(!nxscriptpp::verify_code_objects(a, b), "different/inconclusive code accepted");
    require(!nxscriptpp::verify_code_objects(b, a), "different/inconclusive code accepted in reverse");
}

void test_local()
{
    const auto original = module({100, 0, 0, 83});
    expect(original.get(), original.get(), Stage::exact);
    const auto nops = module({9, 100, 0, 0, 9, 83});
    expect(original.get(), nops.get(), Stage::normalized);
    const auto next = module({110, 0, 0, 100, 0, 0, 83});
    expect(original.get(), next.get(), Stage::normalized);
    const auto wide = module({145, 0, 0, 100, 0, 0, 83});
    expect(original.get(), wide.get(), Stage::exact);
    // Both skip an unreachable LOAD_CONST; POP_TOP using different jump spellings.
    const auto relative = module({110, 4, 0, 100, 1, 0, 1, 100, 0, 0, 83});
    const auto absolute = module({113, 7, 0, 100, 1, 0, 1, 100, 0, 0, 83});
    expect(relative.get(), absolute.get(), Stage::normalized);
    const auto changed = module({100, 1, 0, 83});
    const auto result = nxscriptpp::verify_code_objects(original.get(), changed.get());
    require(result.status == Status::different, "operand conflict was not reported");
}

void test_graph()
{
    const auto original = module({100, 0, 0, 83});
    const auto detour = module({113, 6, 0, 113, 9, 0, 113, 3, 0, 100, 0, 0, 83});
    expect(original.get(), detour.get(), Stage::control_flow);
    const auto dead = module({100, 0, 0, 83, 100, 1, 0, 1});
    expect(original.get(), dead.get(), Stage::control_flow);
    // Same false/true returns; physical order and branch polarity both differ.
    const auto branch = module({101, 0, 0, 114, 10, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    const auto reordered = module({101, 0, 0, 115, 10, 0, 100, 1, 0, 83, 100, 0, 0, 83});
    expect(branch.get(), reordered.get(), Stage::control_flow);
    const auto inverted = module({101, 0, 0, 115, 10, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    reject(branch.get(), inverted.get());
    require(nxscriptpp::verify_code_objects(branch.get(), inverted.get()).stage == Stage::control_flow,
            "negative graph result reports the wrong tier");
    // Do not confuse the stack-preserving short-circuit branch with POP_JUMP.
    const auto short_circuit = module({101, 0, 0, 111, 9, 0, 101, 1, 0, 83});
    const auto pop_branch = module({101, 0, 0, 114, 9, 0, 101, 1, 0, 83});
    reject(short_circuit.get(), pop_branch.get());
    // Removing an arbitrary jump without comparing its effect would wrongly pass this.
    const auto skipped = module({113, 6, 0, 100, 1, 0, 100, 0, 0, 83});
    const auto executed = module({100, 1, 0, 100, 0, 0, 83});
    reject(skipped.get(), executed.get());
    const auto calls = module({101, 0, 0, 131, 0, 0, 1, 101, 1, 0, 131, 0, 0, 1, 100, 2, 0, 83});
    const auto reversed_calls = module({101, 1, 0, 131, 0, 0, 1, 101, 0, 0, 131, 0, 0, 1, 100, 2, 0, 83});
    reject(calls.get(), reversed_calls.get()); // Side-effecting operations cannot commute.
    const auto infinite = module({113, 0, 0});
    const auto cycle = nxscriptpp::verify_code_objects(original.get(), infinite.get());
    require(cycle.status == Status::inconclusive, "jump-only cycle was silently erased");

    // Shared versus duplicated instructions remain inconclusive, rather than
    // permitting a many-to-one match that could hide distinct stateful paths.
    const auto shared = module({101, 0, 0, 114, 6, 0, 100, 0, 0, 83});
    const auto duplicated = module({101, 0, 0, 114, 10, 0, 100, 0, 0, 83, 100, 0, 0, 83});
    require(nxscriptpp::verify_code_objects(shared.get(), duplicated.get()).status == Status::inconclusive,
            "non-bijective graph match accepted");
}

void test_unsupported_and_nested()
{
    const auto protected_code = checked(Py_CompileString("try:\n    x = 1\nfinally:\n    x = 2\n", "fixture.py", Py_file_input));
    auto bytes = raw(protected_code.get());
    // These fixtures have only relative jumps, so a prefix shifts both ends equally.
    Bytes nops{9}; nops.insert(nops.end(), bytes.begin(), bytes.end());
    const auto locally_changed = clone(protected_code.get(), nops);
    expect(protected_code.get(), locally_changed.get(), Stage::normalized);
    Bytes detour{113, 6, 0, 113, 9, 0, 113, 3, 0};
    detour.insert(detour.end(), bytes.begin(), bytes.end());
    const auto complex = clone(protected_code.get(), detour);
    const auto result = nxscriptpp::verify_code_objects(protected_code.get(), complex.get());
    require(result.status == Status::inconclusive && result.stage == Stage::control_flow,
            "exception flow accepted by unsupported graph route");

    auto function_parent = checked(Py_CompileString("def f():\n    return 1\n", "fixture.py", Py_file_input));
    auto* function_outer = reinterpret_cast<PyCodeObject*>(function_parent.get());
    PyObject* function = PyTuple_GET_ITEM(function_outer->co_consts, 0);
    require(PyCode_Check(function), "nested function fixture missing");
    auto function_bytes = raw(function);
    Bytes function_detour{113, 6, 0, 113, 9, 0, 113, 3, 0};
    function_detour.insert(function_detour.end(), function_bytes.begin(), function_bytes.end());
    const auto changed_function = clone(function, function_detour);
    auto function_constants = checked(PyTuple_New(PyTuple_GET_SIZE(function_outer->co_consts)));
    for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(function_outer->co_consts); ++i) {
        PyObject* value = i == 0 ? changed_function.get() : PyTuple_GET_ITEM(function_outer->co_consts, i);
        Py_INCREF(value);
        require(PyTuple_SetItem(function_constants.get(), i, value) == 0, "nested constant fixture failed");
    }
    const auto changed_parent = clone(function_parent.get(), raw(function_parent.get()), function_constants.get());
    expect(function_parent.get(), changed_parent.get(), Stage::control_flow);

    auto parent = checked(Py_CompileString("def gen():\n    yield 1\n", "fixture.py", Py_file_input));
    auto* outer = reinterpret_cast<PyCodeObject*>(parent.get());
    PyObject* generator = nullptr;
    Py_ssize_t constant_index = 0;
    for (; constant_index < PyTuple_GET_SIZE(outer->co_consts); ++constant_index) {
        generator = PyTuple_GET_ITEM(outer->co_consts, constant_index);
        if (PyCode_Check(generator)) break;
    }
    require(generator && PyCode_Check(generator), "generator fixture missing");
    bytes = raw(generator);
    nops = {9}; nops.insert(nops.end(), bytes.begin(), bytes.end());
    const auto generator_nops = clone(generator, nops);
    expect(generator, generator_nops.get(), Stage::normalized);
    detour = {113, 6, 0, 113, 9, 0, 113, 3, 0};
    detour.insert(detour.end(), bytes.begin(), bytes.end());
    const auto generator_detour = clone(generator, detour);
    require(nxscriptpp::verify_code_objects(generator, generator_detour.get()).status == Status::inconclusive,
            "generator resumption accepted by unsupported graph route");
    auto constants = checked(PyTuple_New(PyTuple_GET_SIZE(outer->co_consts)));
    for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(outer->co_consts); ++i) {
        PyObject* value = i == constant_index ? generator_nops.get() : PyTuple_GET_ITEM(outer->co_consts, i);
        Py_INCREF(value);
        require(PyTuple_SetItem(constants.get(), i, value) == 0, "replacing nested fixture failed");
    }
    const auto nested = clone(parent.get(), raw(parent.get()), constants.get());
    expect(parent.get(), nested.get(), Stage::normalized);
}

void test_limits_and_errors()
{
    const auto original = module({100, 0, 0, 83});
    Bytes large(250'001, 9);
    large.insert(large.end(), {100, 0, 0, 83});
    const auto limited = module(large);
    expect(limited.get(), limited.get(), Stage::exact); // Exact route has no slow-tier size cutoff.
    require(nxscriptpp::verify_code_objects(original.get(), limited.get()).status == Status::inconclusive,
            "slow-tier size cutoff not enforced");
    auto deep_constant = checked(PyInt_FromLong(1));
    for (unsigned i = 0; i < 220; ++i)
        deep_constant = checked(PyTuple_Pack(1, deep_constant.get()));
    auto deep_constants = checked(PyTuple_Pack(1, deep_constant.get()));
    const auto deep = clone(original.get(), raw(original.get()), deep_constants.get());
    require(nxscriptpp::verify_code_objects(deep.get(), deep.get()).status == Status::inconclusive,
            "constant nesting cutoff not enforced");
    auto mutable_value = checked(PyList_New(0));
    auto mutable_constants = checked(PyTuple_Pack(1, mutable_value.get()));
    const auto mutable_code = clone(original.get(), raw(original.get()), mutable_constants.get());
    require(nxscriptpp::verify_code_objects(mutable_code.get(), mutable_code.get()).status == Status::inconclusive,
            "mutable constant aliasing was ignored");
    auto integer = checked(PyInt_FromLong(1));
    auto floating = checked(PyFloat_FromDouble(1.0));
    auto items_a = checked(PyTuple_Pack(1, integer.get()));
    auto items_b = checked(PyTuple_Pack(1, floating.get()));
    auto set_a = checked(PyFrozenSet_New(items_a.get()));
    auto set_b = checked(PyFrozenSet_New(items_b.get()));
    auto pool_a = checked(PyTuple_Pack(1, set_a.get()));
    auto pool_b = checked(PyTuple_Pack(1, set_b.get()));
    const auto frozen_a = clone(original.get(), raw(original.get()), pool_a.get());
    const auto frozen_b = clone(original.get(), raw(original.get()), pool_b.get());
    expect(frozen_a.get(), frozen_a.get(), Stage::exact);
    reject(frozen_a.get(), frozen_b.get()); // Python's {1} == {1.0} is too weak for this verifier.
    Bytes chain;
    constexpr unsigned count = 20'000;
    for (unsigned i = 0; i < count; ++i) {
        const auto destination = i == 0 ? (count - 1) * 3 : (i == 1 ? count * 3 : (i - 1) * 3);
        chain.insert(chain.end(), {113, static_cast<std::uint8_t>(destination), static_cast<std::uint8_t>(destination >> 8)});
    }
    chain.insert(chain.end(), {100, 0, 0, 83});
    const auto long_chain = module(chain);
    expect(original.get(), long_chain.get(), Stage::control_flow);
    for (const Bytes& bad : {Bytes{0}, Bytes{100, 0}, Bytes{113, 1, 0}, Bytes{145, 0, 0, 9},
                             Bytes{100, 255, 255, 83}, Bytes{107, 12, 0, 83}}) {
        const auto malformed = module(bad);
        bool threw = false;
        try { nxscriptpp::verify_code_objects(original.get(), malformed.get()); }
        catch (const std::runtime_error&) { threw = true; }
        require(threw, "malformed bytecode classified as a normal comparison result");
    }
}
} // namespace

int main()
{
    Py_FrozenFlag = 1; Py_IgnoreEnvironmentFlag = 1; Py_NoSiteFlag = 1;
    Py_InitializeEx(0);
    int status = 0;
    try {
        test_local(); test_graph(); test_unsupported_and_nested(); test_limits_and_errors();
        std::cout << "Staged native verifier checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; status = 1; }
    Py_Finalize();
    return status;
}
