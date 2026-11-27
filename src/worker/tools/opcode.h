#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace nxscriptpp {

struct DecodedInstructions {
    std::vector<std::uint8_t> code;
    std::vector<std::uint8_t> lines;
};

// Expand NeoX instructions and relocate jumps and the Python 2.7 co_lnotab.
// Throws std::runtime_error for malformed bytecode or unrepresentable offsets.
DecodedInstructions decode_instructions(std::span<const std::uint8_t> code,
                                        std::span<const std::uint8_t> lines);

// Transform a bare Python 2.7 marshal code object, including nested code objects.
// Only instruction and line-table strings change; no Python runtime is needed.
std::vector<std::uint8_t> deobfuscate(std::span<const std::uint8_t> payload);

// Select direct/fused/combo encodings without crossing jump or line boundaries.
// Jumps and co_lnotab are relocated to the resulting encoded instruction groups.
// Throws std::runtime_error for undefined opcodes or malformed bytecode.
DecodedInstructions encode_instructions(std::span<const std::uint8_t> code,
                                        std::span<const std::uint8_t> lines);

// Obfuscate every code object in a bare Python 2.7 marshal payload.
std::vector<std::uint8_t> obfuscate(std::span<const std::uint8_t> payload);

} // namespace nxscriptpp
