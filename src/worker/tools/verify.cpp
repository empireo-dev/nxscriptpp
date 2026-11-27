#include "verify.h"
#include "opcode_encode_tables.h"

#include <Python.h>
#include <code.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nxscriptpp {
namespace {
using Status = VerificationStatus;
using Stage = VerificationStage;
using Result = VerificationResult;
constexpr std::size_t absent = std::numeric_limits<std::size_t>::max();
constexpr unsigned max_depth = 200;
constexpr std::size_t max_slow_instructions = 250'000;
constexpr std::size_t slow_work_budget = 2'000'000;

constexpr bool absolute(unsigned op) { return op == 111 || op == 112 || op == 113 || op == 114 || op == 115 || op == 119; }
constexpr bool relative(unsigned op) { return op == 93 || op == 110 || op == 120 || op == 121 || op == 122 || op == 143; }
constexpr bool unconditional(unsigned op) { return op == 110 || op == 113; }
constexpr bool names(unsigned op) { return op == 90 || op == 91 || op == 95 || op == 96 || op == 97 || op == 98 || op == 101 || op == 106 || op == 108 || op == 109 || op == 116; }

PyObject* item(PyObject* tuple, unsigned index)
{
    if (!PyTuple_Check(tuple) || index >= static_cast<std::size_t>(PyTuple_GET_SIZE(tuple)))
        throw std::runtime_error("bytecode operand indexes outside its table");
    return PyTuple_GET_ITEM(tuple, index);
}

struct Instruction {
    unsigned opcode;
    unsigned argument;
    std::size_t target = absent;
    PyObject* value = nullptr; // Borrowed, resolved table entry, if applicable.
};

struct Program {
    std::vector<Instruction> instructions;
    bool graph_supported = true;
    bool has_loop_blocks = false;
    bool has_captures = false;
    bool has_literal_build = false;
};

bool membership_test(const Instruction& instruction)
{
    return instruction.opcode == 107 && (instruction.argument == 6 || instruction.argument == 7);
}

Program decode(PyCodeObject* code)
{
    if (!PyString_Check(code->co_code) || !PyTuple_Check(code->co_consts) ||
        !PyTuple_Check(code->co_names) || !PyTuple_Check(code->co_varnames) ||
        !PyTuple_Check(code->co_freevars) || !PyTuple_Check(code->co_cellvars))
        throw std::runtime_error("invalid code-object fields");
    const auto* data = reinterpret_cast<const unsigned char*>(PyString_AS_STRING(code->co_code));
    const auto size = static_cast<std::size_t>(PyString_GET_SIZE(code->co_code));
    Program result;
    result.instructions.reserve(size / 2);
    std::vector<std::size_t> boundaries;
    boundaries.reserve(size / 2 + 1);
    for (std::size_t offset = 0; offset < size;) {
        boundaries.push_back(offset);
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
        Instruction instruction{op, arg};
        if (absolute(op) || relative(op)) {
            const auto target = std::uint64_t{arg} + (relative(op) ? offset : 0);
            if (target > size) throw std::runtime_error("verified jump outside bytecode");
            instruction.target = static_cast<std::size_t>(target);
        } else if (op == 100) instruction.value = item(code->co_consts, arg);
        else if (names(op)) instruction.value = item(code->co_names, arg);
        else if (op >= 124 && op <= 126) instruction.value = item(code->co_varnames, arg);
        else if (op >= 135 && op <= 137) {
            const auto cells = static_cast<unsigned>(PyTuple_GET_SIZE(code->co_cellvars));
            instruction.value = arg < cells ? item(code->co_cellvars, arg) : item(code->co_freevars, arg - cells);
        }
        if (op == 107 && arg > 11) throw std::runtime_error("invalid comparison operand");
        if (op == 130 && arg > 3) throw std::runtime_error("invalid raise operand");
        // Implicit block-stack/exception/resumption edges need a richer model.
        if (op == 81 || op == 86 || op == 88 || op == 121 || op == 122 || op == 143)
            result.graph_supported = false;
        if (op == 80 || op == 87 || op == 119 || op == 120)
            result.has_loop_blocks = true;
        if (op == 134) result.has_captures = true; // MAKE_CLOSURE
        if (op == 102 || (membership_test(instruction) && !result.instructions.empty() &&
            result.instructions.back().opcode == 103))
            result.has_literal_build = true;
        result.instructions.push_back(instruction);
    }
    boundaries.push_back(size);
    for (auto& instruction : result.instructions) {
        if (instruction.target == absent) continue;
        const auto it = std::lower_bound(boundaries.begin(), boundaries.end(), instruction.target);
        if (it == boundaries.end() || *it != instruction.target)
            throw std::runtime_error("invalid verified jump target");
        instruction.target = static_cast<std::size_t>(it - boundaries.begin());
    }
    return result;
}

// Slot order is representation; names and cell/free roles are bindings.
// Reject ambiguous tables rather than guessing which duplicate name was meant.
std::optional<std::vector<std::string_view>> binding_names(PyObject* tuple)
{
    std::vector<std::string_view> names;
    names.reserve(PyTuple_GET_SIZE(tuple));
    for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(tuple); ++i) {
        auto* value = PyTuple_GET_ITEM(tuple, i);
        if (!PyString_CheckExact(value)) return {};
        names.emplace_back(PyString_AS_STRING(value), PyString_GET_SIZE(value));
    }
    std::sort(names.begin(), names.end());
    if (std::adjacent_find(names.begin(), names.end()) != names.end()) return {};
    return names;
}

// Canonicalize only compiler-shaped closure construction. The i-th supplied
// cell belongs to the i-th name in the CHILD's freevars, not the parent's slots.
// Loads are side-effect-free, but cannot be reordered across an incoming jump.
bool normalize_closures(Program& code)
{
    const auto size = code.instructions.size();
    std::vector<bool> targeted(size + 1, false);
    for (const auto& instruction : code.instructions)
        if (instruction.target != absent) targeted[instruction.target] = true;
    for (std::size_t make = 0; make < size; ++make) {
        if (code.instructions[make].opcode != 134) continue; // MAKE_CLOSURE
        if (make < 2) return false;
        const auto& constant = code.instructions[make - 1];
        const auto& tuple = code.instructions[make - 2];
        if (constant.opcode != 100 || !constant.value || !PyCode_Check(constant.value) ||
            tuple.opcode != 102) return false; // BUILD_TUPLE
        auto* child = reinterpret_cast<PyCodeObject*>(constant.value);
        if (!PyTuple_Check(child->co_freevars)) return false;
        const auto count = static_cast<std::size_t>(PyTuple_GET_SIZE(child->co_freevars));
        if (tuple.argument != count || count > make - 2) return false;
        const auto names = binding_names(child->co_freevars);
        if (!names) return false;
        const auto start = make - 2 - count;
        std::vector<std::pair<std::string_view, Instruction>> captures;
        captures.reserve(count);
        for (std::size_t i = start; i <= make; ++i)
            if (i != start && targeted[i]) return false;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& load = code.instructions[start + i];
            if (load.opcode != 135) return false; // LOAD_CLOSURE
            auto* name = PyTuple_GET_ITEM(child->co_freevars, i);
            captures.emplace_back(std::string_view(PyString_AS_STRING(name), PyString_GET_SIZE(name)), load);
        }
        std::sort(captures.begin(), captures.end(), [](const auto& a, const auto& b) {
            return a.first < b.first;
        });
        for (std::size_t i = 0; i < count; ++i)
            code.instructions[start + i] = captures[i].second;
    }
    return true;
}

// Only compiler-style immutable constants are compared. In particular, equal
// mutable lists can have different aliasing behavior and must not certify code.
bool scalar(PyObject* value)
{
    return value == Py_None || value == Py_Ellipsis || PyBool_Check(value) ||
        PyInt_CheckExact(value) || PyLong_CheckExact(value) || PyFloat_CheckExact(value) ||
        PyComplex_CheckExact(value) || PyString_CheckExact(value) || PyUnicode_CheckExact(value);
}

std::vector<PyObject*> set_items(PyObject* value)
{
    struct Release { void operator()(PyObject* object) const { Py_XDECREF(object); } };
    std::unique_ptr<PyObject, Release> iterator(PyObject_GetIter(value));
    if (!iterator) { PyErr_Clear(); throw std::runtime_error("cannot iterate frozen constant"); }
    std::vector<PyObject*> items;
    items.reserve(static_cast<std::size_t>(PySet_Size(value)));
    while (PyObject* item = PyIter_Next(iterator.get())) {
        items.push_back(item); // The immutable set retains ownership.
        Py_DECREF(item);
    }
    if (PyErr_Occurred()) { PyErr_Clear(); throw std::runtime_error("frozen constant iteration failed"); }
    return items;
}

std::optional<std::size_t> literal_hash(PyObject* value, std::size_t& work, unsigned depth = 0)
{
    if (depth >= max_depth || work == 0) return {};
    --work;
    auto hash = std::hash<PyTypeObject*>{}(Py_TYPE(value));
    const auto mix = [](std::size_t a, std::size_t b) { return std::rotl(a, 7) ^ b; };
    if (PyTuple_CheckExact(value)) {
        for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(value); ++i) {
            const auto element = literal_hash(PyTuple_GET_ITEM(value, i), work, depth + 1);
            if (!element) return {};
            hash = mix(hash, *element);
        }
    } else if (PyFrozenSet_CheckExact(value)) {
        for (PyObject* item : set_items(value)) {
            const auto element = literal_hash(item, work, depth + 1);
            if (!element) return {};
            hash ^= std::rotl(*element, 7); // Order-independent, still checked by exact comparison.
        }
    } else if (PyFloat_CheckExact(value)) {
        hash = mix(hash, std::hash<std::uint64_t>{}(std::bit_cast<std::uint64_t>(PyFloat_AS_DOUBLE(value))));
    } else if (PyComplex_CheckExact(value)) {
        const auto number = PyComplex_AsCComplex(value);
        hash = mix(mix(hash, std::hash<std::uint64_t>{}(std::bit_cast<std::uint64_t>(number.real))),
                          std::hash<std::uint64_t>{}(std::bit_cast<std::uint64_t>(number.imag)));
    } else if (scalar(value)) {
        const auto native = PyObject_Hash(value);
        if (native == -1 && PyErr_Occurred()) { PyErr_Clear(); throw std::runtime_error("constant hashing failed"); }
        hash = mix(hash, static_cast<std::size_t>(native));
    } else return {};
    return hash;
}

struct Pair {
    PyObject* left;
    PyObject* right;
    bool operator==(const Pair&) const = default;
};
struct PairHash {
    std::size_t operator()(const Pair& pair) const noexcept
    {
        return std::hash<PyObject*>{}(pair.left) ^ std::rotl(std::hash<PyObject*>{}(pair.right), 1);
    }
};

// A view maps original instruction indices through NOPs and jump chains.
// Ordered matching keeps every other instruction in its original order.
// When skipping non-adjacent transfers it also checks all fallthrough edges.
struct View {
    std::vector<std::size_t> resolve;
    std::vector<std::size_t> nodes;
    bool acyclic_transfers = true;
};

View normalize(const Program& code, bool all_transfers, bool ordered)
{
    const auto size = code.instructions.size();
    View view;
    view.resolve.assign(size + 1, absent);
    view.resolve[size] = size;
    std::vector<std::uint8_t> state(size, 0);
    std::vector<std::size_t> chain;
    for (std::size_t start = 0; start < size; ++start) {
        if (view.resolve[start] != absent) continue;
        auto current = start;
        chain.clear();
        while (view.resolve[current] == absent) {
            if (state[current]) {
                view.acyclic_transfers = false;
                return view; // Never erase an infinite jump/NOP cycle.
            }
            const auto& instruction = code.instructions[current];
            const bool skip = instruction.opcode == 9 || (unconditional(instruction.opcode) &&
                              (all_transfers || instruction.target == current + 1));
            if (!skip) {
                view.resolve[current] = current;
                break;
            }
            state[current] = 1;
            chain.push_back(current);
            current = instruction.opcode == 9 ? current + 1 : instruction.target;
        }
        for (const auto index : chain) view.resolve[index] = view.resolve[current];
    }
    if (ordered) {
        view.nodes.reserve(size);
        for (std::size_t i = 0; i < size; ++i)
            if (view.resolve[i] == i) view.nodes.push_back(i);
    }
    return view;
}

class Comparison {
public:
    explicit Comparison(VerificationMiss* miss) : _miss(miss) {}
    Result code(PyCodeObject* left, PyCodeObject* right);

private:
    Result constant(PyObject* left, PyObject* right);
    std::optional<unsigned> literal_depth(PyObject* value, unsigned depth = 0);
    bool normalize_tuples(Program& code);
    Result operand(const Instruction& left, const Instruction& right);
    Result ordered(const Program& left, const Program& right);
    Result local(const Program& left, const Program& right, bool all_transfers = false);
    Result graph(const Program& left, const Program& right);
    const Program& program(PyCodeObject* code);
    bool spend(std::size_t work);

    std::unordered_map<PyCodeObject*, Program> _programs;
    std::unordered_map<Pair, Result, PairHash> _comparisons;
    struct Release { void operator()(PyObject* object) const { Py_DECREF(object); } };
    // Own synthesized constants until every cached comparison has finished.
    std::vector<std::unique_ptr<PyObject, Release>> _tuple_constants;
    unsigned _depth = 0;
    std::size_t _remaining_work = slow_work_budget;
    VerificationMiss* _miss;
};

Result same(Stage stage) { return {Status::same, stage, "matched supported operations and control flow"}; }
Result mismatch(Stage stage) { return {Status::inconclusive, stage, "instruction structures do not match supported rules"}; }
Stage higher(Stage a, Stage b) { return std::max(a, b); }

void normalize_local_transfers(Program& code)
{
    const auto size = code.instructions.size();
    std::vector<bool> targeted(size + 1, false);
    for (const auto& instruction : code.instructions)
        if (instruction.target != absent) targeted[instruction.target] = true;
    // A short circuit can retain a known builtin bool, then immediately
    // consume it in another test. Fold only that taken edge. The fallthrough
    // still pops the bool, and an arbitrary truthy object is never folded.
    for (std::size_t i = 1; i < size; ++i) {
        auto& branch = code.instructions[i];
        if (targeted[i] || code.instructions[i - 1].opcode != 12 ||
            (branch.opcode != 111 && branch.opcode != 112) || branch.target <= i)
            continue;
        auto value = branch.opcode == 112;
        auto at = branch.target;
        for (unsigned skipped = 0; skipped < 8 && at < size && code.instructions[at].opcode == 12;
             ++skipped) {
            value = !value;
            ++at;
        }
        if (at == size) continue;
        const auto& consumer = code.instructions[at];
        if (consumer.opcode != 114 && consumer.opcode != 115) continue;
        branch.target = value == (consumer.opcode == 115) ? consumer.target : at + 1;
        branch.opcode = branch.opcode == 112 ? 115 : 114;
        targeted[branch.target] = true;
    }
    // No instruction or protected region can enter this epilogue, and
    // RETURN_VALUE/RAISE_VARARGS cannot fall through to it.
    if (size >= 3) {
        const auto& terminal = code.instructions[size - 3];
        auto& none = code.instructions[size - 2];
        auto& ret = code.instructions[size - 1];
        if ((terminal.opcode == 83 || terminal.opcode == 130) &&
            !targeted[size - 2] && !targeted[size - 1] &&
            none.opcode == 100 && none.value == Py_None && ret.opcode == 83) {
            none = Instruction{9, 0};
            ret = Instruction{9, 0};
        }
    }
    const auto invert = [](unsigned op) { return op == 114 ? 115u : 114u; };
    for (std::size_t i = 1; i < size; ++i) {
        if (targeted[i] || (code.instructions[i].opcode != 114 && code.instructions[i].opcode != 115))
            continue;
        auto at = i;
        auto branch = code.instructions[i];
        while (at > 0 && !targeted[at] && code.instructions[at - 1].opcode == 12) {
            // Only the first NOT can invoke a user-defined truth test.
            // The rest of the chain and the branch consume builtin booleans.
            branch.opcode = invert(branch.opcode);
            --at;
        }
        if (at != i) {
            code.instructions[at] = branch;
            for (auto removed = at + 1; removed <= i; ++removed)
                code.instructions[removed] = Instruction{9, 0};
        }
        if (at > 0 && !targeted[at]) {
            auto& test = code.instructions[at - 1];
            if (test.opcode == 107 && (test.argument == 7 || test.argument == 9)) {
                // IN/NOT IN and IS/IS NOT produce builtin bool values.
                --test.argument;
                code.instructions[at].opcode = invert(branch.opcode);
            }
        }
    }
}

const Program& Comparison::program(PyCodeObject* code)
{
    if (const auto it = _programs.find(code); it != _programs.end()) return it->second;
    return _programs.emplace(code, decode(code)).first->second;
}

bool Comparison::spend(std::size_t work)
{
    if (work > _remaining_work) return false;
    _remaining_work -= work;
    return true;
}

std::optional<unsigned> Comparison::literal_depth(PyObject* value, unsigned depth)
{
    if (depth >= max_depth || !spend(1)) return {};
    if (scalar(value)) return 0;
    if (!PyTuple_CheckExact(value)) return {};
    unsigned height = 1;
    for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(value); ++i) {
        const auto child = literal_depth(PyTuple_GET_ITEM(value, i), depth + 1);
        if (!child) return {};
        height = std::max(height, *child + 1);
    }
    return height;
}

bool Comparison::normalize_tuples(Program& code)
{
    struct Literal {
        std::size_t end;
        PyObject* value;
        std::optional<unsigned> depth;
    };
    const auto size = code.instructions.size();
    std::vector<bool> targeted(size + 1, false);
    for (const auto& instruction : code.instructions)
        if (instruction.target != absent) targeted[instruction.target] = true;
    std::vector<Literal> stack;
    for (std::size_t i = 0; i < size; ++i) {
        if (!spend(1)) return false;
        auto& instruction = code.instructions[i];
        // A target may start a new expression, but cannot enter one midway.
        if (targeted[i]) stack.clear();
        if (instruction.opcode == 102 && instruction.argument == 2 && i + 1 < size &&
            !targeted[i + 1] && code.instructions[i + 1].opcode == 92 &&
            code.instructions[i + 1].argument == 2) {
            // The tuple never escapes. Unpacking two stack values reverses
            // them exactly as ROT_TWO does, without re-evaluating either.
            instruction = Instruction{2, 0};
            code.instructions[++i] = Instruction{9, 0};
            stack.clear();
            continue;
        }
        if (instruction.opcode == 100) {
            stack.push_back({i, instruction.value, {}});
            continue;
        }
        const bool membership_list = instruction.opcode == 103 && i + 1 < size &&
            !targeted[i + 1] && membership_test(code.instructions[i + 1]);
        // CPython 2.7 can fold a constant list consumed by IN or NOT IN
        // into a tuple. Both containers test the same items in order.
        if ((instruction.opcode != 102 && !membership_list) || instruction.argument > stack.size()) {
            stack.clear();
            continue;
        }
        const auto count = instruction.argument;
        const auto first = stack.size() - count;
        unsigned depth = 1;
        bool supported = true;
        for (std::size_t j = first; j < stack.size(); ++j) {
            auto& child = stack[j];
            if (!child.depth) child.depth = literal_depth(child.value);
            if (!child.depth) { supported = false; break; }
            depth = std::max(depth, *child.depth + 1);
        }
        if (!supported || depth >= max_depth) {
            stack.clear();
            continue;
        }
        if (!spend(count + 1)) return false;
        std::unique_ptr<PyObject, Release> tuple(PyTuple_New(count));
        if (!tuple) { PyErr_Clear(); throw std::runtime_error("creating normalized tuple constant failed"); }
        for (std::size_t j = 0; j < count; ++j) {
            const auto& child = stack[first + j];
            Py_INCREF(child.value);
            PyTuple_SET_ITEM(tuple.get(), j, child.value);
            // Only child roots remain live; their interiors were already erased.
            // This makes even nested tuple normalization linear in instructions.
            code.instructions[child.end] = Instruction{9, 0};
        }
        auto* value = tuple.get();
        _tuple_constants.push_back(std::move(tuple));
        instruction = Instruction{100, 0, absent, value};
        stack.resize(first);
        stack.push_back({i, value, depth});
    }
    return true;
}

Result Comparison::constant(PyObject* left, PyObject* right)
{
    if (_depth >= max_depth)
        return {Status::inconclusive, Stage::exact, "constant/code comparison nesting limit reached"};
    ++_depth;
    struct Pop { unsigned& depth; ~Pop() { --depth; } } pop{_depth};
    if (Py_TYPE(left) != Py_TYPE(right))
        return {Status::different, Stage::exact, "constant types differ"};
    if (PyCode_Check(left))
        return code(reinterpret_cast<PyCodeObject*>(left), reinterpret_cast<PyCodeObject*>(right));
    if (PyTuple_CheckExact(left)) {
        if (PyTuple_GET_SIZE(left) != PyTuple_GET_SIZE(right))
            return {Status::different, Stage::exact, "constant tuples differ"};
        auto result = same(Stage::exact);
        for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(left); ++i) {
            const auto compared = constant(PyTuple_GET_ITEM(left, i), PyTuple_GET_ITEM(right, i));
            if (!compared) return compared;
            result.stage = higher(result.stage, compared.stage);
        }
        return result;
    }
    if (PyFrozenSet_CheckExact(left)) {
        if (PySet_Size(left) != PySet_Size(right))
            return {Status::different, Stage::exact, "frozen constant sets differ"};
        std::unordered_multimap<std::size_t, PyObject*> candidates;
        for (PyObject* value : set_items(right)) {
            if (!spend(1)) return {Status::inconclusive, Stage::exact, "constant comparison budget exhausted"};
            const auto hash = literal_hash(value, _remaining_work);
            if (!hash) return {Status::inconclusive, Stage::exact, "unsupported frozen constant element or comparison limit reached"};
            candidates.emplace(*hash, value);
        }
        for (PyObject* value : set_items(left)) {
            const auto hash = literal_hash(value, _remaining_work);
            if (!hash) return {Status::inconclusive, Stage::exact, "unsupported frozen constant element or comparison limit reached"};
            const auto range = candidates.equal_range(*hash);
            auto matched = candidates.end();
            for (auto it = range.first; it != range.second; ++it) {
                if (!spend(1)) return {Status::inconclusive, Stage::exact, "constant comparison budget exhausted"};
                const auto compared = constant(value, it->second);
                if (compared) { matched = it; break; }
                if (compared.status == Status::inconclusive) return compared;
            }
            if (matched == candidates.end()) return {Status::different, Stage::exact, "frozen constant values/types differ"};
            candidates.erase(matched);
        }
        return same(Stage::exact);
    }
    if (!scalar(left)) return {Status::inconclusive, Stage::exact, "unsupported or mutable constant type"};
    bool equal;
    if (PyFloat_Check(left)) {
        const double a = PyFloat_AS_DOUBLE(left), b = PyFloat_AS_DOUBLE(right);
        equal = std::memcmp(&a, &b, sizeof(double)) == 0;
    } else if (PyComplex_Check(left)) {
        const auto a = PyComplex_AsCComplex(left), b = PyComplex_AsCComplex(right);
        equal = std::memcmp(&a.real, &b.real, sizeof(double)) == 0 &&
                std::memcmp(&a.imag, &b.imag, sizeof(double)) == 0;
    } else {
        const int compared = PyObject_RichCompareBool(left, right, Py_EQ);
        if (compared < 0) {
            PyErr_Clear();
            throw std::runtime_error("Python constant comparison failed");
        }
        equal = compared != 0;
    }
    return equal ? same(Stage::exact) : Result{Status::different, Stage::exact, "constant or referenced name differs"};
}

Result Comparison::operand(const Instruction& left, const Instruction& right)
{
    if (left.value && right.value) return constant(left.value, right.value);
    if (left.value || right.value) return mismatch(Stage::exact);
    if (left.target != absent && right.target != absent) return same(Stage::exact); // Caller compares destinations.
    return left.argument == right.argument ? same(Stage::exact) :
        Result{Status::different, Stage::exact, "instruction operands differ"};
}

Result Comparison::ordered(const Program& left, const Program& right)
{
    if (left.instructions.size() != right.instructions.size()) return mismatch(Stage::exact);
    auto result = same(Stage::exact);
    for (std::size_t i = 0; i < left.instructions.size(); ++i) {
        const auto& a = left.instructions[i];
        const auto& b = right.instructions[i];
        if (a.opcode != b.opcode || a.target != b.target) return mismatch(Stage::exact);
        const auto compared = operand(a, b);
        if (!compared) return compared;
        result.stage = higher(result.stage, compared.stage);
    }
    return result;
}

Result Comparison::local(const Program& left, const Program& right, bool all_transfers)
{
    const auto a = normalize(left, all_transfers, true), b = normalize(right, all_transfers, true);
    if (!a.acyclic_transfers || !b.acyclic_transfers || a.nodes.size() != b.nodes.size())
        return mismatch(Stage::normalized);
    const auto ranks = [](const View& view, std::size_t size) {
        std::vector<std::size_t> rank(size + 1, absent);
        rank[size] = view.nodes.size();
        for (std::size_t i = 0; i < view.nodes.size(); ++i) rank[view.nodes[i]] = i;
        return rank;
    };
    const auto ar = ranks(a, left.instructions.size()), br = ranks(b, right.instructions.size());
    if (ar[a.resolve.front()] != br[b.resolve.front()])
        return mismatch(Stage::normalized);
    auto result = same(Stage::normalized);
    for (std::size_t i = 0; i < a.nodes.size(); ++i) {
        const auto& x = left.instructions[a.nodes[i]];
        const auto& y = right.instructions[b.nodes[i]];
        if (all_transfers && (x.opcode == 114 || x.opcode == 115) && (y.opcode == 114 || y.opcode == 115)) {
            const auto edges = [](const View& view, const auto& rank, std::size_t at, const Instruction& branch) {
                const auto taken = rank[view.resolve[branch.target]];
                const auto fall = rank[view.resolve[at + 1]];
                return branch.opcode == 114 ? std::pair{taken, fall} : std::pair{fall, taken};
            };
            if (edges(a, ar, a.nodes[i], x) != edges(b, br, b.nodes[i], y))
                return mismatch(Stage::normalized);
            continue;
        }
        const auto xop = unconditional(x.opcode) ? 113 : x.opcode;
        const auto yop = unconditional(y.opcode) ? 113 : y.opcode;
        if (xop != yop) return mismatch(Stage::normalized);
        // Keep each ordinary instruction and its fallthrough. Resumption
        // after YIELD uses the same checked edge. The runtime block stack
        // still uses the matching operands of SETUP and transfers below.
        const bool falls_through = !unconditional(xop) &&
            xop != 80 && xop != 83 && xop != 119 && xop != 130;
        if (all_transfers && falls_through &&
            ar[a.resolve[a.nodes[i] + 1]] != br[b.resolve[b.nodes[i] + 1]])
            return mismatch(Stage::normalized);
        if (x.target != absent && y.target != absent && ar[a.resolve[x.target]] != br[b.resolve[y.target]])
            return mismatch(Stage::normalized);
        const auto compared = operand(x, y);
        if (!compared) return {compared.status, higher(Stage::normalized, compared.stage), compared.reason};
        result.stage = higher(result.stage, compared.stage);
    }
    return result;
}

struct Successors {
    std::array<std::size_t, 2> nodes{};
    unsigned count = 0;
};

Successors successors(const Program& code, std::size_t index, const View& view)
{
    const auto& instruction = code.instructions[index];
    const auto next = view.resolve[index + 1];
    // A BREAK unwinds the active loop; its destination was checked on
    // the paired SETUP_LOOP. Exception and generator blocks are excluded.
    if (instruction.opcode == 80 || instruction.opcode == 83 || instruction.opcode == 130)
        return {};
    if (instruction.opcode == 119)
        return {{{view.resolve[instruction.target], 0}}, 1};
    if (instruction.opcode == 120)
        return {{{next, view.resolve[instruction.target]}}, 2};
    if (instruction.opcode == 114) return {{{view.resolve[instruction.target], next}}, 2}; // False, true.
    if (instruction.opcode == 115) return {{{next, view.resolve[instruction.target]}}, 2};
    // Keep short-circuit and iterator edge roles, including their distinct stack effects.
    if (instruction.opcode == 111 || instruction.opcode == 112 || instruction.opcode == 93)
        return {{{next, view.resolve[instruction.target]}}, 2}; // Fallthrough, taken.
    return {{{next, 0}}, 1};
}

Result Comparison::graph(const Program& left, const Program& right)
{
    const auto a = normalize(left, true, false), b = normalize(right, true, false);
    if (!a.acyclic_transfers || !b.acyclic_transfers)
        return {Status::inconclusive, Stage::control_flow, "cyclic jump-only detour is not normalized"};
    const auto an = left.instructions.size(), bn = right.instructions.size();
    std::vector<std::size_t> forward(an + 1, absent), reverse(bn + 1, absent);
    std::vector<std::pair<std::size_t, std::size_t>> pending;
    pending.emplace_back(a.resolve[0], b.resolve[0]);
    auto result = same(Stage::control_flow);
    while (!pending.empty()) {
        const auto [i, j] = pending.back(); pending.pop_back();
        if (!spend(1)) return {Status::inconclusive, Stage::control_flow, "verification work budget exhausted"};
        if (forward[i] != absent || reverse[j] != absent) {
            if (forward[i] != j || reverse[j] != i) return mismatch(Stage::control_flow);
            continue;
        }
        forward[i] = j; reverse[j] = i;
        if (i == an || j == bn) {
            if (i != an || j != bn) return mismatch(Stage::control_flow);
            continue;
        }
        const auto& x = left.instructions[i];
        const auto& y = right.instructions[j];
        // POP_JUMP_IF_TRUE/FALSE have identical stack effects; compare false/true
        // successors instead of physical taken/fallthrough spelling.
        const auto xop = x.opcode == 115 ? 114 : x.opcode;
        const auto yop = y.opcode == 115 ? 114 : y.opcode;
        if (xop != yop) return mismatch(Stage::control_flow);
        const auto compared = operand(x, y);
        if (!compared) return {compared.status, higher(Stage::control_flow, compared.stage), compared.reason};
        result.stage = higher(result.stage, compared.stage);
        const auto xs = successors(left, i, a), ys = successors(right, j, b);
        if (xs.count != ys.count) return mismatch(Stage::control_flow);
        for (unsigned edge = 0; edge < xs.count; ++edge)
            pending.emplace_back(xs.nodes[edge], ys.nodes[edge]);
    }
    return result;
}

Result Comparison::code(PyCodeObject* left, PyCodeObject* right)
{
    const Pair pair{reinterpret_cast<PyObject*>(left), reinterpret_cast<PyObject*>(right)};
    if (const auto it = _comparisons.find(pair); it != _comparisons.end()) return it->second;
    if (_depth >= max_depth)
        return {Status::inconclusive, Stage::exact, "nested-code verification depth limit reached"};
    ++_depth;
    struct Pop { unsigned& depth; ~Pop() { --depth; } } pop{_depth};
    const auto& a = program(left);
    const auto& b = program(right);
    // A pending entry also prevents recursive constant/code cycles from succeeding.
    _comparisons.emplace(pair, Result{Status::inconclusive, Stage::exact, "recursive code constants"});
    const auto finish = [&](Result result) {
        _comparisons[pair] = result;
        if (!result && _miss && PyString_CheckExact(left->co_name) &&
            (_depth > _miss->depth || (_depth == _miss->depth && left->co_firstlineno > _miss->first_line))) {
            *_miss = {left->co_firstlineno, _depth,
                std::string(PyString_AS_STRING(left->co_name), PyString_GET_SIZE(left->co_name))};
        }
        return result;
    };
    if (left->co_argcount != right->co_argcount || left->co_nlocals != right->co_nlocals || left->co_flags != right->co_flags)
        return finish({Status::different, Stage::exact, "code argument/local layout or flags differ"});
    Stage metadata_stage = Stage::exact;
    for (const auto& [x, y] : {Pair{left->co_name, right->co_name}, Pair{left->co_varnames, right->co_varnames}}) {
        const auto compared = constant(x, y);
        if (!compared) return finish(compared);
        metadata_stage = higher(metadata_stage, compared.stage);
    }
    const auto ac = binding_names(left->co_cellvars), af = binding_names(left->co_freevars);
    const auto bc = binding_names(right->co_cellvars), bf = binding_names(right->co_freevars);
    const auto disjoint = [](const auto& cells, const auto& free) {
        for (const auto name : cells)
            if (std::binary_search(free.begin(), free.end(), name)) return false;
        return true;
    };
    if (!ac || !af || !bc || !bf || !disjoint(*ac, *af) || !disjoint(*bc, *bf))
        return finish({Status::inconclusive, Stage::normalized, "ambiguous closure binding tables"});
    if (*ac != *bc || *af != *bf)
        return finish({Status::different, Stage::normalized, "closure binding names or cell/free roles differ"});
    for (const auto& [x, y] : {Pair{left->co_freevars, right->co_freevars},
                              Pair{left->co_cellvars, right->co_cellvars}})
        if (!constant(x, y)) metadata_stage = Stage::normalized;
    // Function docs are stored outside the instruction stream. Module/class docs
    // are ordinary STORE_NAME operations, not necessarily constant-pool slot zero.
    if (left->co_flags & CO_NEWLOCALS) {
        const auto doc = [](PyCodeObject* code) -> PyObject* {
            PyObject* value = PyTuple_GET_SIZE(code->co_consts) ? item(code->co_consts, 0) : Py_None;
            return PyString_Check(value) || PyUnicode_Check(value) ? value : Py_None;
        };
        const auto compared = constant(doc(left), doc(right));
        if (!compared) return finish(compared);
    }
    auto result = ordered(a, b);
    // A nested normalized comparison cannot certify its parent's capture tuple
    // in isolation. Even if the raw parent loads match, check their associations.
    if (result && metadata_stage == Stage::exact &&
        (result.stage == Stage::exact || (!a.has_captures && !b.has_captures)))
        return finish(result);
    if (a.instructions.size() > max_slow_instructions || b.instructions.size() > max_slow_instructions ||
        !spend(a.instructions.size() + b.instructions.size()))
        return finish({Status::inconclusive, Stage::normalized, "slow verification size/work limit reached"});
    std::optional<Program> closure_a, closure_b;
    const auto normalized_view = [this](const Program& source, std::optional<Program>& storage) -> const Program* {
        const bool closures = source.has_captures;
        if (!closures && !source.has_literal_build) return &source;
        storage = source;
        if (closures && !normalize_closures(*storage)) return nullptr;
        if (source.has_literal_build && !normalize_tuples(*storage)) return nullptr;
        return &*storage;
    };
    const auto* ca = normalized_view(a, closure_a);
    const auto* cb = normalized_view(b, closure_b);
    if (!ca || !cb)
        return finish({Status::inconclusive, Stage::normalized, "unsupported closure construction or normalization work limit"});
    result = local(*ca, *cb);
    if (result) { result.stage = higher(result.stage, metadata_stage); return finish(result); }
    const bool graph_supported = a.graph_supported && b.graph_supported;
    const bool ordered_flow = !graph_supported || a.has_loop_blocks || b.has_loop_blocks;
    if (!spend(a.instructions.size() + b.instructions.size()))
        return finish({Status::inconclusive, Stage::control_flow, "verification work budget exhausted"});
    if (ordered_flow) {
        result = local(*ca, *cb, true);
        if (result) {
            result.stage = higher(result.stage, metadata_stage);
            return finish(result);
        }
    }
    const auto can_rewrite = [](const Program& source) {
        const auto& ops = source.instructions;
        const auto size = ops.size();
        const bool trailing_return = size >= 3 && ops.back().opcode == 83 &&
            ops[size - 2].opcode == 100 && ops[size - 2].value == Py_None &&
            (ops[size - 3].opcode == 83 || ops[size - 3].opcode == 130);
        return trailing_return || std::any_of(ops.begin(), ops.end(),
            [](const Instruction& i) { return i.opcode == 12 || (i.opcode == 107 && (i.argument == 7 || i.argument == 9)); });
    };
    const bool rewrite_a = can_rewrite(*ca), rewrite_b = can_rewrite(*cb);
    std::optional<Program> left_rewrite, right_rewrite;
    if ((rewrite_a || rewrite_b) && spend(a.instructions.size() + b.instructions.size())) {
        if (rewrite_a) {
            left_rewrite = *ca;
            normalize_local_transfers(*left_rewrite);
        }
        if (rewrite_b) {
            right_rewrite = *cb;
            normalize_local_transfers(*right_rewrite);
        }
        const auto& left_view = left_rewrite ? *left_rewrite : *ca;
        const auto& right_view = right_rewrite ? *right_rewrite : *cb;
        // Keep the original comparison available. A targeted branch on only
        // one side can prevent a rewrite that was legal on the other side.
        result = local(left_view, right_view, ordered_flow);
        if (result) {
            result.stage = higher(result.stage, metadata_stage);
            return finish(result);
        }
    }
    if (!graph_supported)
        return finish({Status::inconclusive, Stage::control_flow, "implicit exception or generator flow requires exact or local matching"});
    result = graph(*ca, *cb);
    if (!result && (left_rewrite || right_rewrite)) {
        result = graph(left_rewrite ? *left_rewrite : *ca, right_rewrite ? *right_rewrite : *cb);
    }
    result.stage = higher(result.stage, metadata_stage);
    return finish(result);
}
} // namespace

VerificationResult verify_code_objects(PyObject* original, PyObject* rebuilt, VerificationMiss* miss)
{
    if (!original || !rebuilt || !PyCode_Check(original) || !PyCode_Check(rebuilt))
        throw std::invalid_argument("verification requires two code objects");
    if (miss) *miss = {};
    Comparison comparison(miss);
    auto result = comparison.code(reinterpret_cast<PyCodeObject*>(original), reinterpret_cast<PyCodeObject*>(rebuilt));
    if (result && miss) *miss = {};
    return result;
}
} // namespace nxscriptpp
