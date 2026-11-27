#include "marshal.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <stdexcept>
#include <string>

namespace nxscriptpp::marshal {
namespace {

constexpr std::size_t no_reference = std::numeric_limits<std::size_t>::max();
constexpr unsigned max_depth = 1000;

[[noreturn]] void invalid(std::size_t offset, const std::string& message)
{
    throw std::runtime_error(message + " at marshal offset " + std::to_string(offset));
}

bool equal(std::span<const std::uint8_t> left, std::span<const std::uint8_t> right)
{
    return std::ranges::equal(left, right);
}

void append_int(std::vector<std::uint8_t>& output, std::uint32_t value)
{
    for (unsigned shift = 0; shift < 32; shift += 8)
        output.push_back(static_cast<std::uint8_t>(value >> shift));
}

} // namespace

MarshalCode::MarshalCode(std::span<const std::uint8_t> payload) : _payload(payload)
{
    read(0, 'c');
    if (_pos != _payload.size())
        invalid(_pos, "trailing bytes after code object");
}

const std::vector<CodeFields>& MarshalCode::get_codes() const noexcept
{
    return _codes;
}

std::size_t MarshalCode::skip(std::size_t size)
{
    if (size > _payload.size() - _pos)
        invalid(_pos, "truncated marshal field");
    const auto start = _pos;
    _pos += size;
    return start;
}

std::uint8_t MarshalCode::read_byte()
{
    return _payload[skip(1)];
}

std::int32_t MarshalCode::read_int()
{
    const auto start = skip(4);
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value |= std::uint32_t{_payload[start + i]} << (8 * i);
    return std::bit_cast<std::int32_t>(value);
}

std::size_t MarshalCode::read_count()
{
    const auto value = read_int();
    if (value < 0 || static_cast<std::size_t>(value) > _payload.size() - _pos)
        invalid(_pos - 4, "invalid marshal length");
    return static_cast<std::size_t>(value);
}

StringField MarshalCode::read(unsigned depth, char expected)
{
    if (depth >= max_depth)
        invalid(_pos, "marshal nesting limit exceeded");
    const auto start = _pos;
    const auto kind = static_cast<char>(read_byte());
    // 's' requests any of the three byte-string representations.
    if (expected && kind != expected && !(expected == 's' && (kind == 't' || kind == 'R')))
        invalid(start, "unexpected marshal type");

    if (kind == 's' || kind == 't' || kind == 'R') {
        std::size_t ref = no_reference;
        std::span<const std::uint8_t> value;
        if (kind == 'R') {
            const auto index = read_int();
            if (index < 0 || static_cast<std::size_t>(index) >= _strings.size())
                invalid(start, "invalid marshal string reference");
            ref = static_cast<std::size_t>(index);
            value = _strings[ref];
        } else {
            const auto size = read_count();
            value = _payload.subspan(skip(size), size);
            if (kind == 't') {
                ref = _strings.size();
                _strings.push_back(value);
            }
        }
        const StringField field{start, _pos, value, kind, ref};
        if (kind == 'R')
            _references.push_back(field);
        return field;
    }

    switch (kind) {
    case 'c': {
        skip(16); // argcount, nlocals, stacksize, flags
        const auto instructions = read(depth + 1, 's');
        for (unsigned i = 0; i < 5; ++i) // consts, names, varnames, freevars, cellvars
            read(depth + 1, '(');
        const auto filename = read(depth + 1, 's');
        const auto name = read(depth + 1, 's');
        skip(4); // firstlineno
        const auto lines = read(depth + 1, 's');
        _codes.push_back({instructions, filename, name, lines});
        break;
    }
    case '(': case '[': case '<': case '>': {
        const auto count = read_count();
        for (std::size_t i = 0; i < count; ++i)
            read(depth + 1);
        break;
    }
    case '{':
        while (true) {
            if (_pos == _payload.size())
                invalid(_pos, "unterminated marshal dictionary");
            if (_payload[_pos] == '0') {
                ++_pos;
                break;
            }
            read(depth + 1);
            read(depth + 1);
        }
        break;
    case 'u':
        skip(read_count());
        break;
    case 'f':
        skip(read_byte());
        break;
    case 'x':
        skip(read_byte());
        skip(read_byte());
        break;
    case 'l': {
        const auto count = static_cast<std::int64_t>(read_int());
        const auto digits = static_cast<std::uint64_t>(count < 0 ? -count : count);
        if (digits > (_payload.size() - _pos) / 2)
            invalid(_pos, "truncated marshal long");
        skip(static_cast<std::size_t>(digits) * 2);
        break;
    }
    case 'i': skip(4); break;
    case 'I': case 'g': skip(8); break;
    case 'y': skip(16); break;
    case 'N': case 'F': case 'T': case 'S': case '.': break;
    default:
        invalid(start, "unknown marshal type " + std::to_string(static_cast<unsigned char>(kind)));
    }
    return {}; // Only byte strings have a returned field.
}

std::vector<std::uint8_t> MarshalCode::replace_strings(std::vector<StringChange> changes) const
{
    // Patches reference existing buffers; no second copy of each replacement is needed.
    struct Patch {
        StringField field;
        std::span<const std::uint8_t> value;
    };
    std::vector<Patch> patches;
    patches.reserve(changes.size());
    std::vector<bool> changed_refs(_strings.size(), false);
    bool has_changed_refs = false;
    for (const auto& change : changes) {
        if (equal(change.field.value, change.value))
            continue;
        patches.push_back({change.field, change.value});
        if (change.field.kind == 't') {
            changed_refs[change.field.ref] = true;
            has_changed_refs = true;
        }
    }

    // Replacing an interned definition must not change unrelated uses of its old
    // value. Keep its table slot, but serialize those references as plain strings.
    if (has_changed_refs) {
        std::ranges::sort(patches, {}, [](const Patch& patch) { return patch.field.start; });
        const auto explicit_count = patches.size();
        for (const auto& field : _references) {
            if (!changed_refs[field.ref])
                continue;
            const auto end = patches.begin() + static_cast<std::ptrdiff_t>(explicit_count);
            const auto it = std::lower_bound(patches.begin(), end, field.start,
                [](const Patch& patch, std::size_t start) { return patch.field.start < start; });
            if (it == end || it->field.start != field.start)
                patches.push_back({field, field.value});
        }
    }
    std::ranges::sort(patches, {}, [](const Patch& patch) { return patch.field.start; });

    std::size_t output_size = _payload.size();
    std::size_t end = 0;
    for (const auto& patch : patches) {
        if (patch.field.start < end || patch.field.end > _payload.size() ||
            patch.field.end < patch.field.start)
            throw std::logic_error("overlapping or invalid marshal string patches");
        if (patch.value.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
            throw std::runtime_error("replacement marshal string exceeds 32-bit length");
        const auto removed = patch.field.end - patch.field.start;
        const auto added = 5 + patch.value.size();
        if (added > removed && added - removed > std::numeric_limits<std::size_t>::max() - output_size)
            throw std::runtime_error("marshal output size overflow");
        output_size = output_size - removed + added;
        end = patch.field.end;
    }

    std::vector<std::uint8_t> output;
    output.reserve(output_size);
    end = 0;
    for (const auto& patch : patches) {
        const auto unchanged = _payload.subspan(end, patch.field.start - end);
        output.insert(output.end(), unchanged.begin(), unchanged.end());
        output.push_back(patch.field.kind == 't' ? 't' : 's');
        append_int(output, static_cast<std::uint32_t>(patch.value.size()));
        output.insert(output.end(), patch.value.begin(), patch.value.end());
        end = patch.field.end;
    }
    const auto tail = _payload.subspan(end);
    output.insert(output.end(), tail.begin(), tail.end());
    return output;
}

} // namespace nxscriptpp::marshal
