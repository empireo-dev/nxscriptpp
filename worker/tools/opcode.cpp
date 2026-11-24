#include "opcode.h"
#include "opcode_tables.h"
#include "opcode_encode_tables.h"
#include "marshal.h"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace nxscriptpp {
namespace {

using namespace opcode_tables;
constexpr auto max_offset = std::uint32_t{0x7fffffff};

enum class JumpKind : std::uint8_t { none, absolute, relative };

// CPython 2.7 hasjabs/hasjrel, including loop and exception handlers.
constexpr JumpKind jump_kind(std::uint8_t opcode)
{
    switch (opcode) {
    case 111: case 112: case 113: case 114: case 115: case 119:
        return JumpKind::absolute;
    case 93: case 110: case 120: case 121: case 122: case 143:
        return JumpKind::relative;
    default:
        return JumpKind::none;
    }
}

struct Instruction {
    std::uint32_t operand;
    // Encoded byte offset initially; stable instruction index after resolution.
    std::uint32_t target;
    std::uint8_t opcode;
    JumpKind jump;
    bool extended;

    std::uint32_t get_width() const noexcept
    {
        return opcode < have_argument ? 1 : (extended ? 6 : 3);
    }
};

struct Boundary {
    std::uint32_t encoded;
    std::uint32_t instruction;
    bool jump_target; // Combo continuations are line boundaries, never jump targets.
};

struct ExpandedCode {
    std::vector<Instruction> instructions;
    std::vector<Boundary> boundaries;
    std::vector<std::uint32_t> jumps;
};

[[noreturn]] void invalid(std::size_t offset, const std::string& message)
{
    throw std::runtime_error(message + " at byte " + std::to_string(offset));
}

struct Slot {
    std::uint8_t opcode;
    std::uint32_t operand;
};

Slot read_slot(std::span<const std::uint8_t> data, std::size_t& offset)
{
    // Every caller has already checked that an opcode byte is available.
    const auto opcode = data[offset++];
    std::uint32_t operand = 0;
    if (opcode >= have_argument) {
        if (data.size() - offset < 2)
            invalid(offset - 1, "truncated operand");
        operand = std::uint32_t{data[offset]} | (std::uint32_t{data[offset + 1]} << 8);
        offset += 2;
    }
    return {opcode, operand};
}

ExpandedCode expand(std::span<const std::uint8_t> data, bool obfuscated)
{
    if (data.size() > max_offset)
        throw std::runtime_error("bytecode exceeds Python 2.7's signed 32-bit offset range");
    ExpandedCode result;
    auto& instructions = result.instructions;
    auto& boundaries = result.boundaries;
    // Avoid a counting pass; this covers typical mixed 1/3-byte input streams.
    instructions.reserve(data.size() / 2);
    boundaries.reserve(data.size() / 2 + 1);

    std::size_t offset = 0;
    while (offset < data.size()) {
        const auto start = static_cast<std::uint32_t>(offset);
        auto [opcode, operand] = read_slot(data, offset);
        bool extended = false;
        std::uint32_t prefix = 0;
        while (opcode == (obfuscated ? encoded_extended_arg : stock_extended_arg)) {
            // The final operand must fit CPython 2.7's signed 32-bit argument.
            // A second prefix is only valid when preceding high words are zero.
            if (prefix != 0 || operand > 0x7fff || offset == data.size())
                invalid(start, "invalid EXTENDED_ARG");
            prefix = operand;
            extended = true;
            const auto next = read_slot(data, offset);
            opcode = next.opcode;
            operand = next.operand;
            if (opcode < have_argument)
                invalid(start, "EXTENDED_ARG before an operand-free instruction");
        }
        operand |= prefix << 16;

        if (!obfuscated && encode_direct[opcode] == unsupported_opcode)
            invalid(start, "Unexpected instruction: undefined stock opcode " + std::to_string(opcode));
        const auto& row = decode[obfuscated ? opcode : encode_direct[opcode]];
        if (!row.count)
            invalid(start, "Unexpected instruction: undefined NeoX opcode " + std::to_string(opcode));
        if (instructions.size() > max_offset - row.count)
            invalid(start, "too many expanded instructions");
        const auto boundary_start = boundaries.size();
        boundaries.push_back({start, static_cast<std::uint32_t>(instructions.size()), true});

        // Current tables use slots 0..2 once each. The maximum slot also tells us
        // how many encoded continuation instructions belong to this expansion.
        unsigned slot_count = opcode >= have_argument ? 1 : 0;
        for (unsigned i = 0; i < row.count; ++i) {
            const auto slot = row.operand_slots[i];
            if (slot >= 0)
                slot_count = std::max(slot_count, static_cast<unsigned>(slot) + 1);
        }
        std::array<std::uint32_t, max_expansion_size> operands{operand};
        for (unsigned slot = 1; slot < slot_count; ++slot) {
            if (offset == data.size() || data[offset] != combo_filler)
                invalid(offset, "Unexpected instruction: expected 0xB2 combo continuation");
            boundaries.push_back({static_cast<std::uint32_t>(offset), 0, false});
            if (data.size() - offset < 3)
                invalid(offset, "Unexpected instruction: truncated 0xB2 combo continuation");
            operands[slot] = read_slot(data, offset).operand;
        }

        for (unsigned i = 0; i < row.count; ++i) {
            const auto stock = row.opcodes[i];
            const auto slot = row.operand_slots[i];
            const auto value = slot < 0 ? 0 : operands[static_cast<std::size_t>(slot)]; // Includes 0xAD's implicit zero.
            if (slot > 0)
                boundaries[boundary_start + static_cast<std::size_t>(slot)].instruction =
                    static_cast<std::uint32_t>(instructions.size());
            const auto jump = jump_kind(stock);
            std::uint32_t target = 0;
            if (jump != JumpKind::none) {
                // Relative offsets originate at the END of the entire encoded
                // group, not at the end of this particular expanded instruction.
                const auto address = std::uint64_t{value} + (jump == JumpKind::relative ? offset : 0);
                if (address > data.size())
                    invalid(start, "jump target outside bytecode");
                target = static_cast<std::uint32_t>(address);
                result.jumps.push_back(static_cast<std::uint32_t>(instructions.size()));
            }
            instructions.push_back({value, target, stock, jump, extended && slot == 0});
        }
    }
    boundaries.push_back({static_cast<std::uint32_t>(data.size()),
                          static_cast<std::uint32_t>(instructions.size()), true});

    // Resolve once. Indices remain stable: EXTENDED_ARG is a width flag, so the
    // layout phase never inserts instructions into this vector.
    for (const auto index : result.jumps) {
        auto& instruction = instructions[index];
        const auto it = std::lower_bound(boundaries.begin(), boundaries.end(), instruction.target,
            [](const Boundary& boundary, std::uint32_t target) { return boundary.encoded < target; });
        if (it == boundaries.end() || it->encoded != instruction.target || !it->jump_target)
            invalid(instruction.target, "jump target is not an instruction boundary");
        instruction.target = it->instruction;
    }
    return result;
}

std::vector<std::uint32_t> relocate(ExpandedCode& code)
{
    std::vector<std::uint32_t> offsets(code.instructions.size() + 1);
    bool grew;
    do {
        for (std::size_t i = 0; i < code.instructions.size(); ++i) {
            const auto width = code.instructions[i].get_width();
            if (offsets[i] > max_offset - width)
                throw std::runtime_error("expanded bytecode exceeds signed 32-bit offset range");
            offsets[i + 1] = offsets[i] + width;
        }
        grew = false;
        for (const auto index : code.jumps) {
            auto& instruction = code.instructions[index];
            auto operand = static_cast<std::int64_t>(offsets[instruction.target]);
            if (instruction.jump == JumpKind::relative)
                operand -= offsets[index + 1];
            if (operand < 0 || operand > max_offset)
                throw std::runtime_error("relocated jump operand out of range");
            instruction.operand = static_cast<std::uint32_t>(operand);
            if (operand > 0xffff && !instruction.extended) {
                instruction.extended = true;
                grew = true;
            }
        }
    } while (grew);
    return offsets;
}

std::vector<std::uint8_t> relocate_lines(std::span<const std::uint8_t> lines,
                                        const std::vector<Boundary>& boundaries,
                                        const std::vector<std::uint32_t>& offsets)
{
    if (lines.size() % 2)
        throw std::runtime_error("odd-length Python 2.7 line table");
    std::vector<std::uint8_t> output;
    output.reserve(lines.size());
    std::uint64_t encoded = 0;
    std::uint32_t previous = 0;
    std::size_t boundary = 0;
    for (std::size_t i = 0; i < lines.size(); i += 2) {
        encoded += lines[i];
        const auto line_delta = lines[i + 1];
        if (!line_delta)
            continue;
        // Line addresses are monotonic: walk the sorted boundaries once, rather
        // than performing a new search for every line. Clamp to the code end.
        while (boundary + 1 < boundaries.size() && boundaries[boundary].encoded < encoded)
            ++boundary;
        const auto stock = offsets[boundaries[boundary].instruction];
        auto delta = stock - previous;
        while (delta > 255) {
            output.push_back(255);
            output.push_back(0);
            delta -= 255;
        }
        output.push_back(static_cast<std::uint8_t>(delta));
        output.push_back(line_delta);
        previous = stock;
    }
    return output;
}

void append_operand(std::vector<std::uint8_t>& output, std::uint32_t value)
{
    output.push_back(static_cast<std::uint8_t>(value));
    output.push_back(static_cast<std::uint8_t>(value >> 8));
}

// A group cannot swallow a jump destination or a source-line transition. In
// particular, a continuation slot must never become an independent entry point.
std::vector<bool> fusion_boundaries(const ExpandedCode& code, std::span<const std::uint8_t> lines)
{
    if (lines.size() % 2)
        throw std::runtime_error("odd-length Python 2.7 line table");
    std::vector<bool> barriers(code.instructions.size() + 1, false);
    for (const auto index : code.jumps)
        barriers[code.instructions[index].target] = true;
    std::uint64_t address = 0;
    std::size_t boundary = 0;
    for (std::size_t i = 0; i < lines.size(); i += 2) {
        address += lines[i];
        if (!lines[i + 1])
            continue;
        while (boundary + 1 < code.boundaries.size() && code.boundaries[boundary].encoded < address)
            ++boundary;
        barriers[code.boundaries[boundary].instruction] = true;
    }
    return barriers;
}

bool matches(const ExpandedCode& code, std::size_t first, const OpcodeRow& row,
             const std::vector<bool>& barriers, bool& extended)
{
    if (row.count > code.instructions.size() - first)
        return false;
    extended = false;
    for (unsigned i = 0; i < row.count; ++i) {
        if (i && barriers[first + i])
            return false;
        const auto& instruction = code.instructions[first + i];
        if (instruction.opcode != row.opcodes[i])
            return false;
        const auto slot = row.operand_slots[i];
        if (instruction.opcode >= have_argument && slot < 0 && instruction.operand != 0)
            return false; // Only LOAD_FAST 0 fits the implicit operand of 0xAD.
        if (instruction.extended) {
            if (slot != 0)
                return false; // Continuations and implicit operands cannot carry prefixes.
            extended = true;
        }
        if (instruction.jump != JumpKind::none && i + 1 != row.count)
            return false; // A relative jump must still count from the group's end.
    }
    return true;
}

std::vector<std::uint8_t> choose_encodings(const ExpandedCode& code,
                                          std::span<const std::uint8_t> lines)
{
    const auto barriers = fusion_boundaries(code, lines);
    std::vector<std::uint8_t> choices(code.instructions.size());
    struct Cost {
        std::uint32_t bytes = 0;
        std::uint32_t groups = 0;
    };
    // Patterns contain at most three instructions: only three future costs are
    // needed. Keep one choice per instruction to reconstruct the best partition.
    std::array<Cost, max_expansion_size + 1> costs{};
    for (auto first = code.instructions.size(); first-- > 0;) {
        const auto& instruction = code.instructions[first];
        auto best = costs[(first + 1) % costs.size()];
        best.bytes += instruction.get_width();
        ++best.groups;
        choices[first] = static_cast<std::uint8_t>(encode_direct[instruction.opcode]);
        for (auto candidate = first_fused[instruction.opcode];
             candidate < first_fused[instruction.opcode + 1]; ++candidate) {
            const auto encoding = encode_fused[candidate];
            const auto& row = decode[encoding.opcode];
            bool extended;
            if (!matches(code, first, row, barriers, extended))
                continue;
            auto cost = costs[(first + row.count) % costs.size()];
            cost.bytes += std::uint32_t{encoding.width} + (extended ? 3u : 0u);
            ++cost.groups;
            if (cost.bytes < best.bytes || (cost.bytes == best.bytes && cost.groups < best.groups)) {
                best = cost;
                choices[first] = encoding.opcode;
            }
        }
        costs[first % costs.size()] = best;
    }
    return choices;
}

DecodedInstructions assemble_encoded(ExpandedCode& code, const std::vector<std::uint8_t>& choices,
                                     std::span<const std::uint8_t> lines)
{
    struct Group {
        std::uint32_t first;
        std::uint8_t opcode;
        bool extended;
    };
    std::vector<Group> groups;
    groups.reserve(code.instructions.size());
    std::vector<std::uint32_t> locations(code.instructions.size() + 1);
    std::vector<std::uint32_t> offsets;
    offsets.reserve(code.instructions.size() + 1);
    offsets.push_back(0);
    for (std::size_t first = 0; first < code.instructions.size();) {
        const auto opcode = choices[first];
        const auto& row = decode[opcode];
        bool extended = false;
        unsigned slots = 0;
        for (unsigned i = 0; i < row.count; ++i) {
            extended |= code.instructions[first + i].extended;
            locations[first + i] = static_cast<std::uint32_t>(groups.size());
            if (row.operand_slots[i] >= 0)
                slots = std::max(slots, static_cast<unsigned>(row.operand_slots[i]) + 1);
        }
        const auto width = (slots ? 3 * slots : 1) + (extended ? 3 : 0);
        if (offsets.back() > max_offset - width)
            throw std::runtime_error("encoded bytecode exceeds signed 32-bit offset range");
        offsets.push_back(offsets.back() + width);
        groups.push_back({static_cast<std::uint32_t>(first), opcode, extended});
        first += row.count;
    }
    locations.back() = static_cast<std::uint32_t>(groups.size());

    // Fusion only shortens intervals, and preserves existing prefixes. Therefore
    // relocation cannot require a prefix that was not already present. Large
    // operands in non-head slots were excluded during matching.
    for (const auto index : code.jumps) {
        auto& instruction = code.instructions[index];
        const auto group = locations[index];
        auto operand = static_cast<std::int64_t>(offsets[locations[instruction.target]]);
        if (instruction.jump == JumpKind::relative)
            operand -= offsets[group + 1];
        if (operand < 0 || operand > max_offset || (operand > 0xffff && !instruction.extended))
            throw std::runtime_error("relocated encoded jump operand out of range");
        instruction.operand = static_cast<std::uint32_t>(operand);
    }

    DecodedInstructions result;
    result.code.reserve(offsets.back());
    for (const auto& group : groups) {
        const auto& row = decode[group.opcode];
        std::array<std::uint32_t, max_expansion_size> operands{};
        unsigned slots = 0;
        for (unsigned i = 0; i < row.count; ++i) {
            const auto slot = row.operand_slots[i];
            if (slot >= 0) {
                operands[static_cast<std::size_t>(slot)] = code.instructions[group.first + i].operand;
                slots = std::max(slots, static_cast<unsigned>(slot) + 1);
            }
        }
        if (group.extended) {
            result.code.push_back(encoded_extended_arg);
            append_operand(result.code, operands[0] >> 16);
        }
        result.code.push_back(group.opcode);
        if (slots)
            append_operand(result.code, operands[0]);
        for (unsigned slot = 1; slot < slots; ++slot) {
            result.code.push_back(combo_filler);
            append_operand(result.code, operands[slot]);
        }
    }
    // Reuse the instruction-to-group buffer as an instruction-to-byte mapping.
    for (auto& location : locations)
        location = offsets[location];
    const bool same_layout = std::ranges::all_of(code.boundaries, [&locations](const Boundary& boundary) {
        return locations[boundary.instruction] == boundary.encoded;
    });
    if (same_layout)
        result.lines.assign(lines.begin(), lines.end());
    else
        result.lines = relocate_lines(lines, code.boundaries, locations);
    return result;
}

using InstructionTransform = DecodedInstructions (*)(std::span<const std::uint8_t>,
                                                     std::span<const std::uint8_t>);

std::vector<std::uint8_t> transform_code_objects(std::span<const std::uint8_t> payload,
                                                InstructionTransform transform)
{
    marshal::MarshalCode module(payload);
    std::vector<marshal::StringChange> changes;
    changes.reserve(module.get_codes().size() * 2);
    for (const auto& code : module.get_codes()) {
        try {
            auto result = transform(code.instructions.value, code.lines.value);
            changes.push_back({code.instructions, std::move(result.code)});
            changes.push_back({code.lines, std::move(result.lines)});
        } catch (const std::runtime_error& error) {
            const std::string name(code.name.value.begin(), code.name.value.end());
            throw std::runtime_error("code object '" + name + "': " + error.what());
        }
    }
    return module.replace_strings(std::move(changes));
}

} // namespace

DecodedInstructions decode_instructions(std::span<const std::uint8_t> data,
                                        std::span<const std::uint8_t> lines)
{
    auto expanded = expand(data, true);
    const auto offsets = relocate(expanded);
    DecodedInstructions result;
    result.code.reserve(offsets.back());
    for (const auto& instruction : expanded.instructions) {
        if (instruction.extended) {
            result.code.push_back(stock_extended_arg);
            append_operand(result.code, instruction.operand >> 16);
        }
        result.code.push_back(instruction.opcode);
        if (instruction.opcode >= have_argument)
            append_operand(result.code, instruction.operand);
    }
    const bool same_layout = data.size() == result.code.size() &&
        std::ranges::all_of(expanded.boundaries, [&offsets](const Boundary& boundary) {
            return offsets[boundary.instruction] == boundary.encoded;
        });
    // Match the reference's fast path, including preservation of original bytes
    // when a line table does not need relocation.
    if (same_layout)
        result.lines.assign(lines.begin(), lines.end());
    else
        result.lines = relocate_lines(lines, expanded.boundaries, offsets);
    return result;
}

std::vector<std::uint8_t> deobfuscate(std::span<const std::uint8_t> payload)
{
    return transform_code_objects(payload, decode_instructions);
}

DecodedInstructions encode_instructions(std::span<const std::uint8_t> data,
                                        std::span<const std::uint8_t> lines)
{
    auto code = expand(data, false);
    const auto choices = choose_encodings(code, lines);
    return assemble_encoded(code, choices, lines);
}

std::vector<std::uint8_t> obfuscate(std::span<const std::uint8_t> payload)
{
    return transform_code_objects(payload, encode_instructions);
}

} // namespace nxscriptpp
