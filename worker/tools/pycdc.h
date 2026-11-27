#pragma once

#include "verify.h"
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace nxscriptpp {

enum class PycdcLayout : unsigned {
    structured = 0,
    folded = 1,
    optimizer_gaps = 2,
    distributed_tests = 4,
    explicit_continues = 8,
};

inline constexpr auto pycdc_layouts = [] {
    constexpr auto count = 2 * static_cast<unsigned>(PycdcLayout::explicit_continues);
    std::array<PycdcLayout, count> layouts{};
    for (std::size_t i = 0; i < layouts.size(); ++i)
        layouts[i] = static_cast<PycdcLayout>(i);
    return layouts;
}();

constexpr bool uses_layout(PycdcLayout layout, PycdcLayout option)
{
    return (static_cast<unsigned>(layout) & static_cast<unsigned>(option)) != 0;
}

struct PycdcAlternatives {
    bool folded = false;
    bool optimizer_gaps = false;
    bool distributed_tests = false;
    bool explicit_continues = false;

    bool allows(PycdcLayout layout) const
    {
        return (folded || !uses_layout(layout, PycdcLayout::folded)) &&
            (optimizer_gaps || !uses_layout(layout, PycdcLayout::optimizer_gaps)) &&
            (distributed_tests || !uses_layout(layout, PycdcLayout::distributed_tests)) &&
            (explicit_continues || !uses_layout(layout, PycdcLayout::explicit_continues));
    }
};

struct PycdcScopeLayout {
    int first_line;
    std::string scope;
    PycdcLayout layout;
};

using PycdcLayoutMisses = std::array<VerificationMiss, pycdc_layouts.size()>;
using PycdcLayoutTrial = std::function<bool(PycdcLayout, std::span<const PycdcScopeLayout>, VerificationMiss&)>;
bool try_scoped_pycdc_layouts(const PycdcAlternatives& alternatives, const PycdcLayoutMisses& misses,
                             const PycdcLayoutTrial& trial);

// Reused by one single-threaded worker. No Python interpreter is required.
class Pycdc {
public:
    Pycdc();
    std::string decompile(std::span<const std::uint8_t> bytecode,
                          PycdcLayout layout = PycdcLayout::structured,
                          PycdcAlternatives* alternatives = nullptr,
                          std::span<const PycdcScopeLayout> scoped = {}) const;
};

} // namespace nxscriptpp
