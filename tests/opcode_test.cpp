#include "worker/tools/opcode.h"
#include "worker/tools/opcode_tables.h"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void append(Bytes& output, const Bytes& data)
{
    output.insert(output.end(), data.begin(), data.end());
}

Bytes arg(std::uint8_t opcode, std::uint16_t value)
{
    return {opcode, static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8)};
}

void check(const Bytes& input, const Bytes& lines, const Bytes& expected, const Bytes& expected_lines)
{
    const auto result = nxscriptpp::decode_instructions(input, lines);
    require(result.code == expected, "instruction output differs");
    require(result.lines == expected_lines, "line table differs");
}

void rejects(const Bytes& input, const Bytes& lines = {})
{
    try {
        nxscriptpp::decode_instructions(input, lines);
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("invalid bytecode was accepted");
}

void test_instructions()
{
    // A fused relative jump counts from the end of its encoded group.
    check({0x70, 1, 0, 0x14, 0x53}, {4, 2},
          {1, 110, 2, 0, 1, 1, 83}, {6, 2});

    // Combo operand one belongs to the conditional jump; its slot is also a
    // line-table boundary, but cannot be the target of another jump.
    check({0xa2, 2, 0, 0xb2, 7, 0, 0x14, 0x53}, {3, 1, 4, 2},
          {107, 2, 0, 114, 8, 0, 1, 1, 83}, {3, 1, 5, 2});

    check({0x7a, 4, 0, 0xb2, 9, 0, 0xb2, 2, 0, 0xad, 6, 0}, {},
          {100, 4, 0, 100, 9, 0, 102, 2, 0, 124, 0, 0, 100, 6, 0}, {});

    check({0xa0, 1, 0, 0x77, 2, 0, 0xb2, 10, 0}, {},
          {145, 1, 0, 100, 2, 0, 100, 10, 0}, {});

    // Derive direct encodings rather than maintaining another mapping table.
    const auto encoded = [](std::uint8_t stock) {
        for (unsigned i = 0; i < nxscriptpp::opcode_tables::decode.size(); ++i) {
            const auto& row = nxscriptpp::opcode_tables::decode[i];
            if (row.count == 1 && row.opcodes[0] == stock)
                return static_cast<std::uint8_t>(i);
        }
        throw std::runtime_error("missing direct opcode");
    };
    Bytes input = arg(encoded(113), 6);
    append(input, arg(encoded(113), 40006));
    input.insert(input.end(), 40000, 0x14); // Each expands to POP_TOP; POP_TOP.
    input.push_back(encoded(83));
    Bytes expected = arg(113, 9);
    append(expected, arg(145, 1));
    append(expected, arg(113, static_cast<std::uint16_t>(80009)));
    expected.insert(expected.end(), 80000, 1);
    expected.push_back(83);
    check(input, {}, expected, {});

    rejects({0xb2, 0, 0});
    rejects({0x7a, 0, 0});
    rejects({0});
    rejects({0xa0, 1});
    rejects({0xa0, 0, 0, 0x14});
    rejects({0xa0, 0, 0x80, 0xad, 0, 0});
    rejects({0x14}, {1}); // Odd line table needs relocation.
    rejects(arg(encoded(113), 1)); // Operand interior is not a jump destination.
    input = arg(encoded(113), 6);
    append(input, {0x77, 0, 0, 0xb2, 0, 0});
    rejects(input); // Nor is a combo continuation.
}

void int32(Bytes& output, std::uint32_t value)
{
    for (unsigned shift = 0; shift < 32; shift += 8)
        output.push_back(static_cast<std::uint8_t>(value >> shift));
}

Bytes string(const Bytes& value, char kind = 's')
{
    Bytes output{static_cast<std::uint8_t>(kind)};
    int32(output, static_cast<std::uint32_t>(value.size()));
    append(output, value);
    return output;
}

Bytes code(const Bytes& instructions, const std::vector<Bytes>& constants)
{
    Bytes output{'c'};
    output.resize(17, 0); // Four unchanged integer fields.
    append(output, instructions);
    output.push_back('(');
    int32(output, static_cast<std::uint32_t>(constants.size()));
    for (const auto& constant : constants)
        append(output, constant);
    for (unsigned i = 0; i < 4; ++i) {
        output.push_back('(');
        int32(output, 0);
    }
    append(output, string({'f'}));
    append(output, string({'n'}));
    int32(output, 1);
    append(output, string({}));
    return output;
}

void test_marshal()
{
    // Rewriting an interned definition must preserve an unrelated constant that
    // refers to its old value. A nested code object using that same reference
    // must, independently, receive the decoded instruction string.
    const Bytes reference{'R', 0, 0, 0, 0};
    const auto input = code(string({0x14}, 't'), {reference, code(reference, {})});
    const auto expected = code(string({1, 1}, 't'), {string({0x14}), code(string({1, 1}), {})});
    require(nxscriptpp::deobfuscate(input) == expected, "nested/interned marshal rewrite differs");
    for (std::size_t i = 0; i < input.size(); ++i) {
        try {
            nxscriptpp::deobfuscate(std::span(input).first(i));
        } catch (const std::runtime_error&) {
            continue;
        }
        throw std::runtime_error("truncated marshal was accepted");
    }
}
} // namespace

int main()
{
    try {
        test_instructions();
        test_marshal();
        std::cout << "Opcode restoration checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
