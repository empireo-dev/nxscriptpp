#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace nxscriptpp {

enum class PycdcLayout : unsigned {
    structured = 0,
    folded = 1,
    optimizer_gaps = 2,
    folded_optimizer_gaps = 3,
    distributed_tests = 4,
    folded_distributed_tests = 5,
    optimizer_gaps_distributed_tests = 6,
    all_alternatives = 7,
};

inline constexpr std::array pycdc_layouts{
    PycdcLayout::structured, PycdcLayout::folded,
    PycdcLayout::optimizer_gaps, PycdcLayout::folded_optimizer_gaps,
    PycdcLayout::distributed_tests, PycdcLayout::folded_distributed_tests,
    PycdcLayout::optimizer_gaps_distributed_tests, PycdcLayout::all_alternatives,
};

constexpr bool uses_layout(PycdcLayout layout, PycdcLayout option)
{
    return (static_cast<unsigned>(layout) & static_cast<unsigned>(option)) != 0;
}

struct PycdcAlternatives {
    bool folded = false;
    bool optimizer_gaps = false;
    bool distributed_tests = false;

    bool allows(PycdcLayout layout) const
    {
        return (folded || !uses_layout(layout, PycdcLayout::folded)) &&
            (optimizer_gaps || !uses_layout(layout, PycdcLayout::optimizer_gaps)) &&
            (distributed_tests || !uses_layout(layout, PycdcLayout::distributed_tests));
    }
};

// Reused by one single-threaded worker. No Python interpreter is required.
class Pycdc {
public:
    Pycdc();
    std::string decompile(std::span<const std::uint8_t> bytecode,
                          PycdcLayout layout = PycdcLayout::structured,
                          PycdcAlternatives* alternatives = nullptr) const;
};

} // namespace nxscriptpp
