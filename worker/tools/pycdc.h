#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace nxscriptpp {

// Reused by one single-threaded worker. No Python interpreter is required.
class Pycdc {
public:
    Pycdc();
    std::string decompile(std::span<const std::uint8_t> bytecode) const;
};

} // namespace nxscriptpp
