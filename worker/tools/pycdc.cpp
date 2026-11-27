#include "pycdc.h"

#include <ASTree.h>
#include <data.h>
#include <pyc_module.h>

#include <limits>
#include <sstream>
#include <stdexcept>

namespace nxscriptpp {
namespace {

class DecompilerSession {
public:
    DecompilerSession() { reset_decompiler_state(); }
    ~DecompilerSession() { reset_decompiler_state(); }
};

} // namespace

Pycdc::Pycdc()
{
    if (!PycModule::isSupportedVersion(2, 7))
        throw std::runtime_error("pycdc does not support Python 2.7");
}

std::string Pycdc::decompile(std::span<const std::uint8_t> bytecode, PycdcLayout layout,
                             PycdcAlternatives* alternatives) const
{
    if (bytecode.size() < 9 || bytecode.size() > std::numeric_limits<int>::max())
        throw std::invalid_argument("invalid Python 2.7 bytecode size");
    DecompilerSession session;
    PycBuffer input(bytecode.data(), static_cast<int>(bytecode.size()));
    // The module owns per-file code objects and intern tables. Recreate these
    // for each script; the library and opcode tables remain in the process.
    PycModule module;
    module.loadFromData(input);
    if (module.majorVer() != 2 || module.minorVer() != 7)
        throw std::invalid_argument("expected stock Python 2.7 bytecode");
    if (!input.atEof())
        throw std::invalid_argument("trailing bytes after Python bytecode");
    if (uses_layout(layout, PycdcLayout::folded))
        module.prefer_folded_branches();
    if (uses_layout(layout, PycdcLayout::optimizer_gaps))
        module.prefer_optimizer_gaps();
    if (uses_layout(layout, PycdcLayout::distributed_tests))
        module.prefer_distributed_tests();
    std::ostringstream output;
    decompyle(module.code(), &module, output);
    if (alternatives) {
        alternatives->folded |= module.has_branch_alternative();
        alternatives->optimizer_gaps |= module.has_optimizer_gap();
        alternatives->distributed_tests |= module.has_distributed_test();
    }
    return output.str();
}

} // namespace nxscriptpp
