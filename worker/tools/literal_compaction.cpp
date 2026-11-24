// Native adaptation of nxscript literal-compaction logic.
// MIT notice: third_party/python_modules/LICENSE-literal27.txt.
#include "literal_compaction.h"
#include <Python.h>
#include <algorithm>
#include <cmath>
#include <code.h>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nxscriptpp
{
namespace
{
struct Release {
    void operator()(PyObject *p) const
    {
        Py_XDECREF(p);
    }
};
using Object = std::unique_ptr<PyObject, Release>;
Object checked(PyObject *p)
{
    if (!p) {
        PyErr_Clear();
        throw std::runtime_error("native literal compaction: Python object creation failed");
    }
    return Object(p);
}
Object retain(PyObject *p)
{
    Py_INCREF(p);
    return Object(p);
}
std::string text(PyObject *p)
{
    if (!PyString_Check(p))
        throw std::runtime_error("expected byte string in literal compaction");
    return {PyString_AS_STRING(p), static_cast<std::size_t>(PyString_GET_SIZE(p))};
}
constexpr unsigned depth_limit = 150;
constexpr std::size_t minimum_bytes = 384;
struct Op {
    std::size_t start, end;
    unsigned opcode, arg;
};
bool absolute(unsigned op)
{
    return op == 111 || op == 112 || op == 113 || op == 114 || op == 115 || op == 119;
}
bool relative(unsigned op)
{
    return op == 93 || op == 110 || op == 120 || op == 121 || op == 122 || op == 143;
}
std::vector<Op> decode(const std::string &bytes)
{
    std::vector<Op> ops;
    for (std::size_t i = 0; i < bytes.size();) {
        const auto start = i;
        unsigned op = 0, arg = 0, prefix = 0;
        do {
            if (i == bytes.size())
                throw std::runtime_error("truncated literal instruction");
            op = static_cast<unsigned char>(bytes[i++]);
            arg = 0;
            if (op >= 90) {
                if (bytes.size() - i < 2)
                    throw std::runtime_error("truncated literal operand");
                arg = prefix | static_cast<unsigned char>(bytes[i]) |
                      unsigned(static_cast<unsigned char>(bytes[i + 1])) << 8;
                i += 2;
            } else if (prefix)
                throw std::runtime_error("invalid extended literal operand");
            if (op == 145) {
                if (arg > 32767)
                    throw std::runtime_error("oversized literal operand");
                prefix = arg << 16;
            }
        } while (op == 145);
        ops.push_back({start, i, op, arg});
    }
    return ops;
}
std::string packed(unsigned op, unsigned arg, std::size_t width)
{
    if (width != 3 && width != 6)
        throw std::runtime_error("invalid literal instruction width");
    if (width == 3 && arg > 65535)
        throw std::runtime_error("relocated literal operand overflow");
    std::string out;
    if (width == 6) {
        out += char(145);
        out += char(arg >> 16);
        out += char(arg >> 24);
    }
    out += char(op);
    out += char(arg);
    out += char(arg >> 8);
    return out;
}
bool identifier(const std::string &name)
{
    const auto alpha = [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    if (name.empty() || !alpha(name[0]))
        return false;
    for (unsigned char c : name)
        if (!alpha(c) && !(c >= '0' && c <= '9'))
            return false;
    static const std::unordered_set<std::string> keywords{
        "and",   "as",     "assert", "break", "class",   "continue", "def",  "del",
        "elif",  "else",   "except", "exec",  "finally", "for",      "from", "global",
        "if",    "import", "in",     "is",    "lambda",  "not",      "or",   "pass",
        "print", "raise",  "return", "try",   "while",   "with",     "yield"};
    return !keywords.contains(name);
}
PyObject *entry(PyObject *tuple, unsigned index)
{
    if (!PyTuple_Check(tuple) || index >= static_cast<std::size_t>(PyTuple_GET_SIZE(tuple)))
        throw std::runtime_error("literal table index out of range");
    return PyTuple_GET_ITEM(tuple, index);
}
struct Node {
    enum Kind { scalar, name, call, list, tuple, set, dict } kind;
    std::size_t start, end;
    unsigned depth = 0;
    std::string value;
    std::vector<std::unique_ptr<Node>> children;
    std::string render(unsigned level = 0) const
    {
        if (level >= depth_limit)
            throw std::runtime_error("literal rendering depth limit");
        if (kind == scalar || kind == name)
            return value;
        std::vector<std::string> parts;
        for (const auto &child : children)
            parts.push_back(child->render(level + 1));
        if (kind == call) {
            std::string out = parts[0] + "(";
            for (std::size_t i = 1; i < parts.size(); ++i) {
                if (i > 1)
                    out += ", ";
                out += parts[i];
            }
            return out + ")";
        }
        if (kind == dict) {
            std::vector<std::string> pairs;
            for (std::size_t i = 0; i < parts.size(); i += 2)
                pairs.push_back(parts[i] + ": " + parts[i + 1]);
            parts = std::move(pairs);
        }
        const char left = kind == list    ? '['
                          : kind == tuple ? '('
                                          : '{',
                   right = kind == list    ? ']'
                           : kind == tuple ? ')'
                                           : '}';
        bool small = true;
        std::size_t length = 0;
        for (const auto &part : parts) {
            small &= part.size() < 70;
            length += part.size() + 2;
        }
        std::string out(1, left);
        if (small && length <= 76) {
            for (std::size_t i = 0; i < parts.size(); ++i) {
                if (i)
                    out += ", ";
                out += parts[i];
            }
            if (kind == tuple && parts.size() == 1)
                out += ',';
        } else {
            const std::string pad(level * 4, ' ');
            out += '\n';
            for (const auto &part : parts)
                out += pad + "    " + part + ",\n";
            out += pad;
        }
        return out + right;
    }
};
using Tree = std::unique_ptr<Node>;
} // namespace
struct LiteralCompaction::State {
    Object code;
    std::unordered_map<std::string, std::string> replacements;
    std::string prefix = "_nxscriptpp_literal_";
    std::size_t work = 5'000'000;
    void spend(std::size_t n = 1)
    {
        if (n > work)
            throw std::runtime_error("literal compaction work limit");
        work -= n;
    }
    bool collision(PyObject *value, unsigned depth = 0)
    {
        spend();
        if (depth >= depth_limit)
            throw std::runtime_error("literal constant depth limit");
        if (PyCode_Check(value))
            return collision(reinterpret_cast<PyCodeObject *>(value)->co_consts, depth + 1);
        if (PyTuple_CheckExact(value)) {
            for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(value); ++i)
                if (collision(PyTuple_GET_ITEM(value, i), depth + 1))
                    return true;
        } else if (PyString_CheckExact(value))
            return text(value).find(prefix) != std::string::npos;
        else if (PyUnicode_CheckExact(value))
            return text(checked(PyObject_Repr(value)).get()).find(prefix) != std::string::npos;
        return false;
    }
    std::optional<std::string> scalar(PyObject *value, unsigned depth = 0)
    {
        spend();
        if (depth >= depth_limit)
            return {};
        if (PyTuple_CheckExact(value)) {
            std::string out = "(";
            for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(value); ++i) {
                auto part = scalar(PyTuple_GET_ITEM(value, i), depth + 1);
                if (!part)
                    return {};
                if (i)
                    out += ", ";
                out += *part;
            }
            if (PyTuple_GET_SIZE(value) == 1)
                out += ',';
            return out + ")";
        }
        if (PyFloat_CheckExact(value) && !std::isfinite(PyFloat_AS_DOUBLE(value)))
            return {};
        if (PyComplex_CheckExact(value)) {
            auto v = PyComplex_AsCComplex(value);
            if (!std::isfinite(v.real) || !std::isfinite(v.imag))
                return {};
        }
        if (value != Py_None && !PyBool_Check(value) && !PyString_CheckExact(value) &&
            !PyUnicode_CheckExact(value) && !PyInt_CheckExact(value) && !PyLong_CheckExact(value) &&
            !PyFloat_CheckExact(value) && !PyComplex_CheckExact(value))
            return {};
        return (PyString_CheckExact(value) ? "b" : "") + text(checked(PyObject_Repr(value)).get());
    }
    struct Patch {
        std::size_t start, end;
        std::string bytes;
    };
    Object compact(PyCodeObject *c, unsigned depth = 0)
    {
        spend();
        if (depth >= depth_limit)
            throw std::runtime_error("literal code depth limit");
        std::vector<Object> constants;
        bool changed = false;
        for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(c->co_consts); ++i) {
            auto *value = PyTuple_GET_ITEM(c->co_consts, i);
            auto child = PyCode_Check(value) ? compact(reinterpret_cast<PyCodeObject *>(value), depth + 1)
                                             : retain(value);
            changed |= child.get() != value;
            constants.push_back(std::move(child));
        }
        const auto data = text(c->co_code);
        auto lines = text(c->co_lnotab);
        std::vector<Patch> patches;
        auto ops = data.size() >= minimum_bytes ? decode(data) : std::vector<Op>{};
        spend(ops.size());
        std::vector<std::size_t> targets;
        for (const auto &op : ops)
            if (absolute(op.opcode) || relative(op.opcode)) {
                const auto target = std::uint64_t(op.arg) + (relative(op.opcode) ? op.end : 0);
                if (target > data.size())
                    throw std::runtime_error("literal jump outside code");
                if (target != data.size() &&
                    (std::lower_bound(ops.begin(), ops.end(), target,
                                      [](const Op &x, std::size_t t) { return x.start < t; }) == ops.end() ||
                     std::lower_bound(ops.begin(), ops.end(), target, [](const Op &x, std::size_t t) {
                         return x.start < t;
                     })->start != target))
                    throw std::runtime_error("literal jump into instruction");
                targets.push_back(target);
            }
        std::sort(targets.begin(), targets.end());
        std::vector<Tree> stack;
        const auto flush = [&] {
            for (auto &node : stack) {
                if (!node || node->kind == Node::scalar || node->kind == Node::name ||
                    node->end - node->start < minimum_bytes)
                    continue;
                auto target = std::upper_bound(targets.begin(), targets.end(), node->start);
                if (target != targets.end() && *target < node->end)
                    continue;
                const auto marker = prefix + std::to_string(replacements.size()) + "_";
                const auto index = constants.size();
                if (index > std::numeric_limits<unsigned>::max())
                    throw std::runtime_error("literal constant table overflow");
                patches.push_back({node->start, node->end, packed(100, index, index > 65535 ? 6 : 3)});
                replacements.emplace(marker, node->render());
                constants.push_back(checked(PyString_FromString(marker.c_str())));
            }
            stack.clear();
        };
        for (const auto &op : ops) {
            const auto k = op.opcode;
            if (k == 100 || k == 101 || k == 116) {
                auto node = std::make_unique<Node>();
                node->start = op.start;
                node->end = op.end;
                if (k == 100) {
                    node->kind = Node::scalar;
                    auto value = scalar(entry(c->co_consts, op.arg));
                    if (value)
                        node->value = *value;
                    else
                        node.reset();
                } else {
                    node->kind = Node::name;
                    node->value = text(entry(c->co_names, op.arg));
                    if (!identifier(node->value))
                        node.reset();
                }
                stack.push_back(std::move(node));
                continue;
            }
            if (k == 105) {
                auto node = std::make_unique<Node>();
                node->kind = Node::dict;
                node->start = op.start;
                node->end = op.end;
                stack.push_back(std::move(node));
                continue;
            }
            if (k == 54) {
                if (stack.size() < 3) {
                    stack.clear();
                    continue;
                }
                auto key = std::move(stack.back());
                stack.pop_back();
                auto value = std::move(stack.back());
                stack.pop_back();
                auto &map = stack.back();
                if (!map || map->kind != Node::dict || !key || !value) {
                    map.reset();
                    continue;
                }
                map->depth = std::max({map->depth, key->depth + 1, value->depth + 1});
                if (map->depth >= depth_limit) {
                    map.reset();
                    continue;
                }
                map->children.push_back(std::move(key));
                map->children.push_back(std::move(value));
                map->end = op.end;
                continue;
            }
            const bool call = k == 131 && op.arg < 256, build = k == 102 || k == 103 || k == 104;
            if (!call && !build) {
                flush();
                continue;
            }
            const auto count = std::size_t(op.arg) + (call ? 1 : 0);
            if (count > stack.size()) {
                stack.clear();
                continue;
            }
            const auto first = stack.size() - count;
            bool valid = !(k == 104 && count == 0);
            unsigned height = 0;
            for (std::size_t i = first; i < stack.size(); ++i) {
                valid &= bool(stack[i]);
                if (stack[i])
                    height = std::max(height, stack[i]->depth + 1);
            }
            if (call)
                valid &= stack[first] && stack[first]->kind == Node::name;
            valid &= height < depth_limit;
            Tree node;
            if (valid) {
                node = std::make_unique<Node>();
                node->kind = call ? Node::call : k == 102 ? Node::tuple : k == 103 ? Node::list : Node::set;
                node->start = count ? stack[first]->start : op.start;
                node->end = op.end;
                node->depth = height;
                for (std::size_t i = first; i < stack.size(); ++i)
                    node->children.push_back(std::move(stack[i]));
            }
            stack.resize(first);
            stack.push_back(std::move(node));
        }
        flush();
        if (patches.empty() && !changed)
            return retain(reinterpret_cast<PyObject *>(c));
        std::sort(patches.begin(), patches.end(),
                  [](const Patch &a, const Patch &b) { return a.start < b.start; });
        std::vector<std::size_t> removed(patches.size() + 1, 0);
        for (std::size_t i = 0; i < patches.size(); ++i)
            removed[i + 1] = removed[i] + patches[i].end - patches[i].start - patches[i].bytes.size();
        const auto relocate = [&](std::size_t address) {
            auto it = std::lower_bound(patches.begin(), patches.end(), address,
                                       [](const Patch &p, std::size_t x) { return p.start < x; });
            auto n = static_cast<std::size_t>(it - patches.begin());
            if (n && address < patches[n - 1].end)
                return patches[n - 1].start + patches[n - 1].bytes.size() - removed[n - 1];
            return address - removed[n];
        };
        std::vector<Patch> edits = patches;
        for (const auto &op : ops)
            if (absolute(op.opcode) || relative(op.opcode)) {
                const auto target = std::size_t(op.arg) + (relative(op.opcode) ? op.end : 0);
                const auto operand = relocate(target) - (relative(op.opcode) ? relocate(op.end) : 0);
                if (operand > std::numeric_limits<unsigned>::max())
                    throw std::runtime_error("literal jump operand overflow");
                edits.push_back({op.start, op.end, packed(op.opcode, operand, op.end - op.start)});
            }
        std::sort(edits.begin(), edits.end(),
                  [](const Patch &a, const Patch &b) { return a.start < b.start; });
        std::string output;
        std::size_t end = 0;
        for (const auto &edit : edits) {
            if (edit.start < end)
                throw std::runtime_error("overlapping literal patches");
            output.append(data, end, edit.start - end);
            output += edit.bytes;
            end = edit.end;
        }
        output.append(data, end, data.size() - end);
        // Preserve the original unsigned Python 2.7 line deltas while relocating
        // their addresses. Duplicate addresses can represent multiple line events.
        if (!patches.empty()) {
            std::string relocated;
            std::size_t old_address = 0, new_address = 0;
            if (lines.size() % 2)
                throw std::runtime_error("invalid literal line table");
            for (std::size_t i = 0; i < lines.size(); i += 2) {
                old_address += static_cast<unsigned char>(lines[i]);
                if (old_address > data.size())
                    throw std::runtime_error("literal line offset outside code");
                auto address = relocate(old_address);
                auto delta = address - new_address;
                while (delta > 255) {
                    relocated += char(255);
                    relocated += char(0);
                    delta -= 255;
                }
                relocated += char(delta);
                relocated += lines[i + 1];
                new_address = address;
            }
            lines = std::move(relocated);
        }
        auto pool = checked(PyTuple_New(constants.size()));
        for (std::size_t i = 0; i < constants.size(); ++i)
            PyTuple_SET_ITEM(pool.get(), i, constants[i].release());
        auto bytecode = checked(PyString_FromStringAndSize(output.data(), output.size()));
        auto lnotab = checked(PyString_FromStringAndSize(lines.data(), lines.size()));
        return checked(reinterpret_cast<PyObject *>(
            PyCode_New(c->co_argcount, c->co_nlocals, c->co_stacksize, c->co_flags, bytecode.get(),
                       pool.get(), c->co_names, c->co_varnames, c->co_freevars, c->co_cellvars,
                       c->co_filename, c->co_name, c->co_firstlineno, lnotab.get())));
    }
};
LiteralCompaction::LiteralCompaction(PyObject *original) : _state(std::make_unique<State>())
{
    if (!PyCode_Check(original))
        throw std::invalid_argument("literal compaction requires a code object");
    while (_state->collision(original))
        _state->prefix += 'x';
    _state->code = _state->compact(reinterpret_cast<PyCodeObject *>(original));
}
LiteralCompaction::~LiteralCompaction() = default;
PyObject *LiteralCompaction::get_code() const noexcept
{
    return _state->code.get();
}
bool LiteralCompaction::get_changed() const noexcept
{
    return !_state->replacements.empty();
}
std::string LiteralCompaction::restore(const std::string &source) const
{
    if (!get_changed())
        return source;
    std::string output;
    std::unordered_set<std::string> restored;
    std::size_t cursor = 0;
    for (std::size_t i = 0; i < source.size();) {
        if (source[i] == '#') {
            auto end = source.find('\n', i);
            i = end == std::string::npos ? source.size() : end;
            continue;
        }
        if (source[i] != '\'' && source[i] != '"') {
            ++i;
            continue;
        }
        const auto quote = source[i];
        const auto start = i;
        const bool triple = i + 2 < source.size() && source[i + 1] == quote && source[i + 2] == quote;
        const auto width = triple ? 3u : 1u;
        i += width;
        const auto content = i;
        while (i < source.size()) {
            if (source[i] == '\\') {
                i = std::min(i + 2, source.size());
                continue;
            }
            if (source[i] == quote &&
                (!triple || (i + 2 < source.size() && source[i + 1] == quote && source[i + 2] == quote)))
                break;
            ++i;
        }
        if (i == source.size())
            throw std::runtime_error("unterminated decompiled literal");
        const auto end = i + width;
        auto found = _state->replacements.find(source.substr(content, i - content));
        if (!triple && found != _state->replacements.end()) {
            auto begin = start;
            if (begin && (source[begin - 1] == 'b' || source[begin - 1] == 'u'))
                --begin;
            output.append(source, cursor, begin - cursor);
            output += found->second;
            cursor = end;
            restored.insert(found->first);
        }
        i = end;
    }
    if (restored.size() != _state->replacements.size())
        throw std::runtime_error("decompiler omitted large literal placeholders");
    output.append(source, cursor, source.size() - cursor);
    return output;
}
} // namespace nxscriptpp
