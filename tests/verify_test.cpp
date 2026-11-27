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

void test_local_transfers()
{
    // Compare the polarity of a consuming branch after a single truth test.
    const auto plain = module({101, 0, 0, 114, 10, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    const auto negated = module({101, 0, 0, 12, 115, 11, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    expect(plain.get(), negated.get(), Stage::normalized);
    const auto wrong = module({101, 0, 0, 12, 114, 11, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    reject(plain.get(), wrong.get());

    const auto identity = module({101, 0, 0, 101, 1, 0, 107, 8, 0, 114, 16, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    const auto inverted = module({101, 0, 0, 101, 1, 0, 107, 9, 0, 115, 16, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    expect(identity.get(), inverted.get(), Stage::normalized);
    auto different_comparison = raw(inverted.get());
    different_comparison[7] = 3; // != can invoke arbitrary comparison code.
    reject(identity.get(), module(different_comparison).get());


    const auto double_not = module({101, 0, 0, 12, 12, 114, 12, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    expect(plain.get(), double_not.get(), Stage::normalized);
    const auto consuming = module({101, 0, 0, 114, 16, 0, 101, 1, 0, 114, 16, 0,
                                   100, 0, 0, 83, 100, 1, 0, 83});
    const auto retains_bool = module({101, 0, 0, 12, 12, 111, 11, 0, 101, 1, 0, 114, 18, 0,
                                      100, 0, 0, 83, 100, 1, 0, 83});
    expect(consuming.get(), retains_bool.get(), Stage::normalized);
    const auto retains_object = module({101, 0, 0, 111, 9, 0, 101, 1, 0, 114, 16, 0,
                                        100, 0, 0, 83, 100, 1, 0, 83});
    reject(consuming.get(), retains_object.get()); // May invoke __nonzero__ twice on the same object.
    const auto member = module({101, 0, 0, 101, 1, 0, 107, 6, 0, 114, 16, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    const auto nonmember = module({101, 0, 0, 101, 1, 0, 107, 7, 0, 115, 16, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    expect(member.get(), nonmember.get(), Stage::normalized);
    auto different_branch = raw(nonmember.get());
    different_branch[9] = 114;
    reject(member.get(), module(different_branch).get());

    // A transfer can enter a branch directly, without executing the NOT.
    const auto enters_branch = module({113, 7, 0, 101, 0, 0, 12, 115, 14, 0, 100, 0, 0, 83, 100, 1, 0, 83});
    reject(plain.get(), enters_branch.get());

    const auto ret = module({100, 0, 0, 83});
    const auto epilogue = module({100, 0, 0, 83, 100, 2, 0, 83});
    expect(ret.get(), epilogue.get(), Stage::normalized);
    const auto reachable = module({113, 7, 0, 100, 0, 0, 83, 100, 2, 0, 83});
    reject(ret.get(), reachable.get());

    // A synthetic protected region forces ordered matching of both edges.
    const auto edge_false = module({120, 17, 0, 101, 0, 0, 114, 15, 0, 113, 12, 0, 100, 0, 0, 100, 1, 0, 87, 83});
    const auto edge_true = module({120, 17, 0, 101, 0, 0, 115, 12, 0, 113, 15, 0, 100, 0, 0, 100, 1, 0, 87, 83});
    expect(edge_false.get(), edge_true.get(), Stage::normalized);
    auto changed_edge = raw(edge_true.get());
    changed_edge[7] = 15;
    reject(edge_false.get(), module(changed_edge).get());

    // The loop body is reordered, but setup and both truth paths match.
    const auto loop = module({120, 14, 0, 101, 0, 0, 114, 13, 0, 100, 0, 0, 83, 100, 1, 0, 83, 100, 2, 0, 83});
    const auto reordered_loop = module({120, 14, 0, 101, 0, 0, 115, 13, 0, 100, 1, 0, 83, 100, 0, 0, 83, 100, 2, 0, 83});
    expect(loop.get(), reordered_loop.get(), Stage::control_flow);
    auto moved_setup_target = raw(reordered_loop.get());
    moved_setup_target[1] = 6;
    reject(loop.get(), module(moved_setup_target).get());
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

void test_parallel_assignment()
{
    const auto rotate = module({101, 0, 0, 101, 1, 0, 2, 90, 0, 0, 90, 1, 0, 100, 2, 0, 83});
    const auto unpack = module({101, 0, 0, 101, 1, 0, 102, 2, 0, 92, 2, 0,
                                90, 0, 0, 90, 1, 0, 100, 2, 0, 83});
    expect(rotate.get(), unpack.get(), Stage::normalized);
    auto swapped = raw(unpack.get());
    swapped[13] = 1;
    swapped[16] = 0;
    reject(rotate.get(), module(swapped).get());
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
    expect(protected_code.get(), complex.get(), Stage::normalized);

    // The first branch now skips SETUP_FINALLY. It may not be erased by
    // matching the physical sequence of non-jump instructions.
    detour[1] = 12;
    reject(protected_code.get(), clone(protected_code.get(), detour).get());

    const auto loop = checked(Py_CompileString(
        "while condition:\n    if other: break\ncondition = 2\n", "fixture.py", Py_file_input));
    auto moved_exit = raw(loop.get());
    require(moved_exit[0] == 120 && moved_exit[2] == 0, "loop fixture lacks SETUP_LOOP");
    const unsigned exit = moved_exit[1] + 3;
    require(exit + 3 < moved_exit.size() && moved_exit[exit] == 100, "unexpected loop exit");
    moved_exit[1] += 3; // Point the same block setup at the subsequent store.
    reject(loop.get(), clone(loop.get(), moved_exit).get());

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
    expect(generator, generator_detour.get(), Stage::normalized);

    // A resumption edge can follow a jump-only detour, but it must still
    // reach the POP_TOP that discards the value sent into the generator.
    const auto resumed = module({100, 0, 0, 86, 1, 100, 1, 0, 83});
    const auto resumed_detour = module({100, 0, 0, 86, 113, 10, 0, 113, 10, 0, 1, 100, 1, 0, 83});
    const auto dropped_pop = module({100, 0, 0, 86, 113, 11, 0, 113, 10, 0, 1, 100, 1, 0, 83});
    expect(resumed.get(), resumed_detour.get(), Stage::normalized);
    reject(resumed.get(), dropped_pop.get());
    auto constants = checked(PyTuple_New(PyTuple_GET_SIZE(outer->co_consts)));
    for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(outer->co_consts); ++i) {
        PyObject* value = i == constant_index ? generator_nops.get() : PyTuple_GET_ITEM(outer->co_consts, i);
        Py_INCREF(value);
        require(PyTuple_SetItem(constants.get(), i, value) == 0, "replacing nested fixture failed");
    }
    const auto nested = clone(parent.get(), raw(parent.get()), constants.get());
    expect(parent.get(), nested.get(), Stage::normalized);
}

void test_closure_bindings()
{
    // Controlled fixtures only: permute compiler-produced slots, remap derefs,
    // and (independently) reorder the cells supplied to each MAKE_CLOSURE.
    const char* setup = R"PY(
def rebuild(c, data=None, constants=None, cells=None, free=None):
    return c.__class__(c.co_argcount, c.co_nlocals, c.co_stacksize, c.co_flags,
        c.co_code if data is None else data,
        c.co_consts if constants is None else constants, c.co_names, c.co_varnames,
        c.co_filename, c.co_name, c.co_firstlineno, c.co_lnotab,
        c.co_freevars if free is None else free,
        c.co_cellvars if cells is None else cells)
def instructions(data):
    result = []
    i = 0
    while i < len(data):
        op = ord(data[i]); arg = ord(data[i+1]) + 256*ord(data[i+2]) if op >= 90 else 0
        result.append((i, op, arg)); i += 3 if op >= 90 else 1
    return result
def transform(c, cells, free, derefs=True, captures=True):
    constants = tuple(transform(x,cells,free,derefs,captures) if isinstance(x,type(c)) else x for x in c.co_consts)
    newcells = c.co_cellvars[::-1] if cells else c.co_cellvars
    newfree = c.co_freevars[::-1] if free else c.co_freevars
    oldnames = c.co_cellvars + c.co_freevars
    newnames = newcells + newfree
    data = list(c.co_code); ops = instructions(c.co_code)
    if derefs:
        for offset,op,arg in ops:
            if op in (135,136,137):
                slot = newnames.index(oldnames[arg]); data[offset+1:offset+3] = [chr(slot%256),chr(slot//256)]
    if captures:
        for i,(_,op,arg) in enumerate(ops):
            if op != 134: continue
            childindex = ops[i-1][2]
            oldchild,newchild = c.co_consts[childindex],constants[childindex]
            count = len(oldchild.co_freevars)
            offsets = [ops[k][0] for k in range(i-2-count,i-2)]
            loads = dict((name,data[offset:offset+3]) for name,offset in zip(oldchild.co_freevars,offsets))
            for name,offset in zip(newchild.co_freevars,offsets): data[offset:offset+3] = loads[name]
    return rebuild(c,''.join(data),constants,newcells,newfree)
source = '''def outer(a, b):
    def middle(c, d=3):
        def first(e=4):
            return a - b + c - d + e
        def second():
            return b - a + d - c
        return first, second
    a = a + 1
    return middle
'''
original = compile(source, 'closure.py', 'exec', 0, True)
cells = transform(original,True,False)
free = transform(original,False,True)
both = transform(original,True,True)
wrong_capture = transform(original,False,True,True,False)
wrong_deref = transform(original,True,False,False,True)
# Verify a changed sibling is not hidden by another valid nested comparison.
sibling_wrong = compile(source.replace('b - a + d - c','a - b + d - c'),'closure.py','exec',0,True)
# Cell and free roles must stay distinct even if combined slot/name order agrees.
# Find by name rather than depending on compiler constant-pool layout.
def find(c, name):
    if c.co_name == name: return c
    for x in c.co_consts:
        if isinstance(x,type(c)):
            found = find(x,name)
            if found is not None: return found
leaf = find(original,'first')
role_changed = rebuild(leaf,cells=leaf.co_freevars,free=())
duplicate = rebuild(leaf,free=(leaf.co_freevars[0],)*len(leaf.co_freevars))
renamed = rebuild(leaf,free=('other',)+leaf.co_freevars[1:])
# Unknown tuple-producing instructions must not be guessed through.
parent = find(original,'middle')
parent_changed = find(free,'middle')
ops = instructions(parent_changed.co_code)
make = next(i for i,x in enumerate(ops) if x[1] == 134)
tuple_offset = ops[make-2][0]
data = list(parent_changed.co_code); data[tuple_offset] = chr(103)
unknown_tuple = rebuild(parent_changed,''.join(data))
# An incoming jump into a capture group makes reordering unsafe.
first_load = ops[make-2-len(find(parent_changed,'first').co_freevars)][0]
# Add an unreachable jump; its target must still prohibit the rewrite.
target = first_load + 3
data = parent_changed.co_code + chr(113) + chr(target%256) + chr(target//256)
entered = rebuild(parent_changed,data)
# Runtime sanity check of these controlled positive fixtures, including mutation,
# defaults, sibling captures and a middle scope with both cells and freevars.
def values(code):
    namespace = {}
    exec code in namespace
    middle = namespace['outer'](11,2)
    first,second = middle(7)
    return first(),second()
assert values(original) == values(cells) == values(free) == values(both)
assert values(original) != values(wrong_capture)
)PY";
    auto globals = checked(PyDict_New());
    require(PyDict_SetItemString(globals.get(), "__builtins__", PyEval_GetBuiltins()) == 0,
            "setting fixture builtins failed");
    auto execution = checked(PyRun_String(setup, Py_file_input, globals.get(), globals.get()));
    const auto get = [&](const char* name) {
        auto* value = PyDict_GetItemString(globals.get(), name);
        require(value && PyCode_Check(value), "closure fixture missing"); return value;
    };
    auto* original = get("original");
    expect(original, original, Stage::exact);
    for (const auto* name : {"cells", "free", "both"}) expect(original, get(name), Stage::normalized);
    for (const auto* name : {"wrong_capture", "wrong_deref", "sibling_wrong"}) reject(original, get(name));
    for (const auto* name : {"role_changed", "duplicate", "renamed"}) reject(get("leaf"), get(name));
    reject(get("parent"), get("unknown_tuple"));
    reject(get("parent"), get("entered"));
}

void test_constant_tuples()
{
    const auto base = module({100, 0, 0, 83});
    const auto a = checked(PyInt_FromLong(1)), b = checked(PyInt_FromLong(2));
    const auto tuple = checked(PyTuple_Pack(2, a.get(), b.get()));
    const auto pool = checked(PyTuple_Pack(3, tuple.get(), a.get(), b.get()));
    const Bytes loads{100, 1, 0, 100, 2, 0, 102, 2, 0, 83};
    const Bytes load{100, 0, 0, 83};
    const auto expanded = clone(base.get(), loads, pool.get());
    const auto folded = clone(base.get(), load, pool.get());
    expect(expanded.get(), expanded.get(), Stage::exact);
    expect(expanded.get(), folded.get(), Stage::normalized);
    const auto reversed = clone(base.get(), {100, 2, 0, 100, 1, 0, 102, 2, 0, 83}, pool.get());
    reject(reversed.get(), folded.get());
    const auto wrong_count = clone(base.get(), {100, 1, 0, 100, 2, 0, 102, 1, 0, 83}, pool.get());
    reject(wrong_count.get(), folded.get());

    const auto empty = checked(PyTuple_New(0));
    const auto singleton = checked(PyTuple_Pack(1, tuple.get()));
    const auto nested = checked(PyTuple_Pack(2, tuple.get(), empty.get()));
    const auto nested_pool = checked(PyTuple_Pack(6, nested.get(), a.get(), b.get(), empty.get(), singleton.get(), tuple.get()));
    const auto nested_expanded = clone(base.get(), {100, 1, 0, 100, 2, 0, 102, 2, 0, 102, 0, 0, 102, 2, 0, 83}, nested_pool.get());
    const auto nested_folded = clone(base.get(), load, nested_pool.get());
    expect(nested_expanded.get(), nested_folded.get(), Stage::normalized);
    const auto partially_folded = clone(base.get(), {100, 5, 0, 100, 3, 0, 102, 2, 0, 83}, nested_pool.get());
    expect(partially_folded.get(), nested_folded.get(), Stage::normalized);
    const auto single_expanded = clone(base.get(), {100, 5, 0, 102, 1, 0, 83}, nested_pool.get());
    const auto single_folded = clone(base.get(), {100, 4, 0, 83}, nested_pool.get());
    expect(single_expanded.get(), single_folded.get(), Stage::normalized);
    const auto empty_expanded = clone(base.get(), {102, 0, 0, 83}, nested_pool.get());
    const auto empty_folded = clone(base.get(), {100, 3, 0, 83}, nested_pool.get());
    expect(empty_expanded.get(), empty_folded.get(), Stage::normalized);

    // Jumps to a whole expression and jumps over it remain relocatable.
    const auto jumped_expanded = clone(base.get(), {113, 3, 0, 100, 1, 0, 100, 2, 0, 102, 2, 0, 83}, pool.get());
    const auto jumped_folded = clone(base.get(), {113, 3, 0, 100, 0, 0, 83}, pool.get());
    expect(jumped_expanded.get(), jumped_folded.get(), Stage::normalized);
    const auto over_expanded = clone(base.get(), {110, 9, 0, 100, 1, 0, 100, 2, 0, 102, 2, 0, 100, 1, 0, 83}, pool.get());
    const auto over_folded = clone(base.get(), {110, 3, 0, 100, 0, 0, 100, 1, 0, 83}, pool.get());
    expect(over_expanded.get(), over_folded.get(), Stage::normalized);
    // Jumping into either a later load or BUILD_TUPLE prevents the fold.
    for (unsigned target : {6, 9}) {
        const auto entered = clone(base.get(), {113, static_cast<std::uint8_t>(target), 0,
            100, 1, 0, 100, 2, 0, 102, 2, 0, 83}, pool.get());
        reject(entered.get(), jumped_folded.get());
    }
    // Loads, calls, mutable containers and runtime arithmetic stay significant.
    for (const Bytes& code : {Bytes{101, 0, 0, 100, 2, 0, 102, 2, 0, 83},
                             Bytes{100, 1, 0, 100, 2, 0, 103, 2, 0, 83},
                             Bytes{100, 1, 0, 100, 2, 0, 23, 102, 1, 0, 83},
                             Bytes{101, 0, 0, 131, 0, 0, 100, 2, 0, 102, 2, 0, 83}})
        reject(clone(base.get(), code, pool.get()).get(), folded.get());

    // Reuse the unchanged typed/bit-exact constant comparator, not Python ==.
    const auto zero = checked(PyFloat_FromDouble(0.0));
    const auto negative_zero = checked(PyFloat_FromDouble(-0.0));
    const auto floating = checked(PyFloat_FromDouble(1.0));
    const auto long_int = checked(PyLong_FromLong(1));
    const auto text = checked(PyString_FromString("x"));
    const auto unicode = checked(PyUnicode_FromString("x"));
    const auto complex = checked(PyComplex_FromDoubles(-0.0, 2.0));
    const auto mutable_value = checked(PyList_New(0));
    const auto code_value = checked(Py_CompileString("x=1\n", "fixture.py", Py_file_input));
    const auto check = [&](PyObject* value, PyObject* expected, bool accept) {
        const auto expected_tuple = checked(PyTuple_Pack(1, expected));
        const auto constants = checked(PyTuple_Pack(2, expected_tuple.get(), value));
        const auto lhs = clone(base.get(), {100, 1, 0, 102, 1, 0, 83}, constants.get());
        const auto rhs = clone(base.get(), load, constants.get());
        if (accept) expect(lhs.get(), rhs.get(), Stage::normalized);
        else reject(lhs.get(), rhs.get());
    };
    for (PyObject* value : {a.get(), long_int.get(), text.get(), unicode.get(), complex.get(),
                            Py_True, Py_None, Py_Ellipsis, negative_zero.get()}) check(value, value, true);
    check(a.get(), floating.get(), false);
    check(a.get(), long_int.get(), false);
    check(a.get(), Py_True, false);
    check(zero.get(), negative_zero.get(), false);
    check(text.get(), unicode.get(), false);
    check(mutable_value.get(), mutable_value.get(), false);
    check(code_value.get(), code_value.get(), false);

    // Nested code propagates tier 2 to its parent without requiring execution.
    const auto parent = checked(Py_CompileString("def f():\n    return (1, 2)\n", "fixture.py", Py_file_input));
    auto* parent_code = reinterpret_cast<PyCodeObject*>(parent.get());
    auto left_pool = checked(PyTuple_New(PyTuple_GET_SIZE(parent_code->co_consts)));
    auto right_pool = checked(PyTuple_New(PyTuple_GET_SIZE(parent_code->co_consts)));
    for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(parent_code->co_consts); ++i) {
        auto* value = PyTuple_GET_ITEM(parent_code->co_consts, i);
        if (PyCode_Check(value)) {
            auto lhs = clone(value, loads, pool.get()), rhs = clone(value, load, pool.get());
            Py_INCREF(lhs.get()); PyTuple_SET_ITEM(left_pool.get(), i, lhs.get());
            Py_INCREF(rhs.get()); PyTuple_SET_ITEM(right_pool.get(), i, rhs.get());
        } else {
            Py_INCREF(value); PyTuple_SET_ITEM(left_pool.get(), i, value);
            Py_INCREF(value); PyTuple_SET_ITEM(right_pool.get(), i, value);
        }
    }
    const auto nested_left = clone(parent.get(), raw(parent.get()), left_pool.get());
    const auto nested_right = clone(parent.get(), raw(parent.get()), right_pool.get());
    expect(nested_left.get(), nested_right.get(), Stage::normalized);

    // Deep/untrusted construction is bounded; never recurse/allocate unchecked.
    Bytes deep{100, 1, 0};
    for (unsigned i = 0; i < 220; ++i) deep.insert(deep.end(), {102, 1, 0});
    deep.push_back(83);
    reject(clone(base.get(), deep, pool.get()).get(), single_folded.get());
}

void test_constant_membership()
{
    const auto base = module({100, 0, 0, 83});
    const auto one = checked(PyInt_FromLong(1)), two = checked(PyInt_FromLong(2));
    const auto tuple = checked(PyTuple_Pack(2, one.get(), two.get()));
    const auto pool = checked(PyTuple_Pack(3, tuple.get(), one.get(), two.get()));
    for (const std::uint8_t operation : {6, 7}) {
        const auto expanded = clone(base.get(), {100, 1, 0, 100, 1, 0, 100, 2, 0, 103, 2, 0,
            107, operation, 0, 83}, pool.get());
        const auto folded = clone(base.get(), {100, 1, 0, 100, 0, 0, 107, operation, 0, 83}, pool.get());
        expect(expanded.get(), folded.get(), Stage::normalized);
        const auto swapped = clone(base.get(), {100, 1, 0, 100, 2, 0, 100, 1, 0, 103, 2, 0,
            107, operation, 0, 83}, pool.get());
        reject(swapped.get(), folded.get());
    }
    const auto compare = [&](std::uint8_t container) {
        return clone(base.get(), {100, 1, 0, 100, 1, 0, 100, 2, 0, container, 2, 0, 107, 2, 0, 83},
            pool.get());
    };
    reject(compare(103).get(), compare(102).get());

    // A jump into the expression can supply a different container.
    const auto jumped_list = clone(base.get(), {100, 1, 0, 114, 18, 0, 100, 1, 0,
        100, 1, 0, 100, 2, 0, 103, 2, 0, 107, 6, 0, 83}, pool.get());
    const auto jumped_tuple = clone(base.get(), {100, 1, 0, 114, 12, 0, 100, 1, 0,
        100, 0, 0, 107, 6, 0, 83}, pool.get());
    reject(jumped_list.get(), jumped_tuple.get());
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
        test_constant_tuples(); test_constant_membership(); test_closure_bindings();
        test_local(); test_local_transfers(); test_graph(); test_parallel_assignment();
        test_unsupported_and_nested(); test_limits_and_errors();
        std::cout << "Staged native verifier checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; status = 1; }
    Py_Finalize();
    return status;
}
