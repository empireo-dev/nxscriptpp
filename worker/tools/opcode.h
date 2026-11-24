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

} // namespace nxscriptpp
