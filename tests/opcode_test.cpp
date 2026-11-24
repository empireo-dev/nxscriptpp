#include "worker/tools/opcode.h"
#include "worker/tools/opcode_tables.h"
#include "worker/tools/opcode_encode_tables.h"

#include <array>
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

void check_encoding(const Bytes& input, const Bytes& expected, const Bytes& lines = {})
{
    const auto encoded = nxscriptpp::encode_instructions(input, lines);
    require(encoded.code == expected, "encoded instruction output differs");
    const auto restored = nxscriptpp::decode_instructions(encoded.code, encoded.lines);
    require(restored.code == input, "obfuscation round trip changed instructions");
    require(restored.lines == lines, "obfuscation round trip changed source lines");
}

void test_obfuscation()
{
    check_encoding({1, 1, 1}, {0x1d}); // Prefer a triple to a pair plus a direct opcode.
    check_encoding({100, 4, 0, 100, 9, 0, 102, 2, 0},
                   {0x7a, 4, 0, 0xb2, 9, 0, 0xb2, 2, 0});
    check_encoding({124, 0, 0, 100, 6, 0}, {0xad, 6, 0});
    check_encoding({124, 1, 0, 100, 6, 0}, {0x96, 1, 0, 0xb2, 6, 0});
    check_encoding({107, 2, 0, 114, 8, 0, 1, 1, 83},
                   {0xa2, 2, 0, 0xb2, 7, 0, 0x14, 0x53});
    check_encoding({1, 145, 1, 0, 124, 2, 0}, {0xa0, 1, 0, 0x6a, 2, 0});

    // Fusion must not swallow either kind of boundary.
    const Bytes jump_boundary{113, 6, 0, 100, 1, 0, 100, 2, 0};
    auto encoded = nxscriptpp::encode_instructions(jump_boundary, {});
    require(encoded.code.size() == jump_boundary.size(), "fusion crossed a jump destination");
    require(nxscriptpp::decode_instructions(encoded.code, encoded.lines).code == jump_boundary,
            "jump boundary round trip differs");
    const Bytes line_boundary{100, 1, 0, 100, 2, 0};
    const std::array<std::uint8_t, 2> lines{3, 1};
    encoded = nxscriptpp::encode_instructions(line_boundary, lines);
    require(encoded.code.size() == line_boundary.size(), "fusion crossed a source-line change");
    require(encoded.lines == Bytes({3, 1}), "source-line boundary changed");

    // A non-head stream operand cannot receive EXTENDED_ARG from its filler.
    const Bytes second_prefix{100, 1, 0, 145, 1, 0, 100, 2, 0};
    encoded = nxscriptpp::encode_instructions(second_prefix, {});
    require(encoded.code.size() == second_prefix.size(), "extended operand put in a continuation");
    require(nxscriptpp::decode_instructions(encoded.code, encoded.lines).code == second_prefix,
            "second extended operand round trip differs");

    // A large jump retains its prefix even when fusion makes its target small.
    Bytes large{145, 1, 0, 113, 0x46, 0x9c}; // Absolute target 105542.
    large.insert(large.end(), 105536, 1);
    append(large, arg(113, 0));
    encoded = nxscriptpp::encode_instructions(large, {});
    require(encoded.code.size() < 65536, "large stream was not fused");
    require(nxscriptpp::decode_instructions(encoded.code, encoded.lines).code == large,
            "large relocated jump round trip differs");

    // Every truncation of a required continuation must produce the requested error.
    for (const auto& bad : {Bytes{0x77, 0, 0}, Bytes{0x77, 0, 0, 0x53},
                            Bytes{0x77, 0, 0, 0xb2}, Bytes{0x77, 0, 0, 0xb2, 0},
                            Bytes{0x7a, 0, 0, 0xb2, 0, 0}}) {
        try {
            nxscriptpp::decode_instructions(bad, {});
        } catch (const std::runtime_error& error) {
            require(std::string(error.what()).find("Unexpected instruction") != std::string::npos,
                    "missing combo continuation has the wrong error");
            continue;
        }
        throw std::runtime_error("missing combo continuation was accepted");
    }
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
    require(nxscriptpp::deobfuscate(nxscriptpp::obfuscate(expected)) == expected,
            "nested marshal obfuscation round trip differs");
    for (std::size_t i = 0; i < input.size(); ++i) {
        try {
            nxscriptpp::deobfuscate(std::span(input).first(i));
        } catch (const std::runtime_error&) {
            continue;
        }
        throw std::runtime_error("truncated marshal was accepted");
    }
}
void test_undefined_opcodes()
{
    const auto must_reject = [](auto transform, const Bytes& input) {
        try {
            transform(input);
        } catch (const std::runtime_error& error) {
            require(std::string(error.what()).find("Unexpected instruction") != std::string::npos,
                    "undefined opcode has the wrong error");
            return;
        }
        throw std::runtime_error("undefined opcode was accepted");
    };
    using namespace nxscriptpp::opcode_tables;
    for (unsigned value = 0; value < 256; ++value) {
        const auto opcode = static_cast<std::uint8_t>(value);
        const Bytes unknown = opcode >= have_argument ? arg(opcode, 0) : Bytes{opcode};
        if (!decode[opcode].count) {
            // Put the error after a valid instruction, inside a nested object.
            Bytes instructions{0x0b}; // Encoded NOP.
            append(instructions, unknown);
            must_reject(nxscriptpp::deobfuscate,
                        code(string({0x53}), {code(string(instructions), {})}));
        }
        if (encode_direct[opcode] == unsupported_opcode) {
            Bytes instructions{9}; // Stock NOP.
            append(instructions, unknown);
            must_reject(nxscriptpp::obfuscate,
                        code(string({83}), {code(string(instructions), {})}));
        }
    }
    // Undefined opcode values remain legal as operand bytes.
    const Bytes operand{100, 0, 255};
    const auto encoded = nxscriptpp::encode_instructions(operand, {});
    require(nxscriptpp::decode_instructions(encoded.code, encoded.lines).code == operand,
            "operand bytes were incorrectly validated as opcodes");
}

} // namespace

int main()
{
    try {
        test_instructions();
        test_marshal();
        test_obfuscation();
        test_undefined_opcodes();
        std::cout << "Opcode restoration checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
