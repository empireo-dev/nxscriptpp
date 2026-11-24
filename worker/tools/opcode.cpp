#include "opcode.h"
#include "opcode_tables.h"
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

ExpandedCode expand(std::span<const std::uint8_t> data)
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
        while (opcode == encoded_extended_arg) {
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

        const auto& row = decode[opcode];
        if (!row.count)
            invalid(start, "unexpected NeoX opcode " + std::to_string(opcode));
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
                invalid(offset, "missing combo continuation");
            boundaries.push_back({static_cast<std::uint32_t>(offset), 0, false});
            operands[static_cast<std::size_t>(slot)] = read_slot(data, offset).operand;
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

} // namespace

DecodedInstructions decode_instructions(std::span<const std::uint8_t> data,
                                        std::span<const std::uint8_t> lines)
{
    auto expanded = expand(data);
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
    marshal::MarshalCode module(payload);
    std::vector<marshal::StringChange> changes;
    changes.reserve(module.get_codes().size() * 2);
    for (const auto& code : module.get_codes()) {
        try {
            auto decoded = decode_instructions(code.instructions.value, code.lines.value);
            changes.push_back({code.instructions, std::move(decoded.code)});
            changes.push_back({code.lines, std::move(decoded.lines)});
        } catch (const std::runtime_error& error) {
            const std::string name(code.name.value.begin(), code.name.value.end());
            throw std::runtime_error("code object '" + name + "': " + error.what());
        }
    }
    return module.replace_strings(std::move(changes));
}

} // namespace nxscriptpp
