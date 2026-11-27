#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace nxscriptpp {

enum class PycdcLayout { structured, folded };

// Reused by one single-threaded worker. No Python interpreter is required.
class Pycdc {
public:
    Pycdc();
    std::string decompile(std::span<const std::uint8_t> bytecode,
                          PycdcLayout layout = PycdcLayout::structured,
                          bool* has_alternative = nullptr) const;
};

} // namespace nxscriptpp
