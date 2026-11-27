#include "pycdc.h"

#include <ASTree.h>
#include <data.h>
#include <pyc_module.h>

#include <algorithm>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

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
                             PycdcAlternatives* alternatives, std::span<const PycdcScopeLayout> scoped) const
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
    if (uses_layout(layout, PycdcLayout::explicit_continues))
        module.prefer_explicit_continues();
    if (uses_layout(layout, PycdcLayout::literal_control_flow))
        module.prefer_literal_control_flow();
    static_assert(static_cast<unsigned>(PycdcLayout::folded) == PycModule::fold_branches);
    static_assert(static_cast<unsigned>(PycdcLayout::optimizer_gaps) == PycModule::optimizer_gaps);
    static_assert(static_cast<unsigned>(PycdcLayout::distributed_tests) == PycModule::distribute_tests);
    static_assert(static_cast<unsigned>(PycdcLayout::explicit_continues) == PycModule::explicit_continues);
    static_assert(static_cast<unsigned>(PycdcLayout::literal_control_flow) == PycModule::literal_control_flow);
    std::vector<PycModule::LayoutPreference> preferences;
    preferences.reserve(scoped.size());
    for (const auto& option : scoped)
        preferences.push_back({option.first_line, option.scope, static_cast<unsigned>(option.layout)});
    module.set_scope_layouts(preferences.data(), preferences.size());
    std::ostringstream output;
    decompyle(module.code(), &module, output);
    if (alternatives) {
        alternatives->folded |= module.has_branch_alternative();
        alternatives->optimizer_gaps |= module.has_optimizer_gap();
        alternatives->distributed_tests |= module.has_distributed_test();
        alternatives->explicit_continues |= module.has_explicit_continue();
        alternatives->literal_control_flow |= module.has_literal_control_flow();
    }
    return output.str();
}

bool try_scoped_pycdc_layouts(const PycdcAlternatives& alternatives, const PycdcLayoutMisses& misses,
                             const PycdcLayoutTrial& trial)
{
    const auto best = std::ranges::max_element(misses, {}, &VerificationMiss::first_line);
    if (best->scope.empty() || best->scope == "<module>")
        return false;

    const bool different_misses = std::ranges::any_of(misses, [&](const VerificationMiss& other) {
        return !other.scope.empty() && (other.first_line != best->first_line || other.scope != best->scope);
    });
    const auto can_change_scope = [&](PycdcLayout layout) {
        // A layout that failed to compile can still render this individual
        // function correctly when the other scopes keep the working layout.
        return alternatives.allows(layout) &&
            (different_misses || misses[static_cast<unsigned>(layout)].scope.empty());
    };
    // Changing one function at a time lets independently verified layouts
    // coexist. The full module must still pass the ordinary verifier.
    const auto base = static_cast<PycdcLayout>(best - misses.begin());
    auto focus = *best;
    std::vector<PycdcScopeLayout> scopes;
    unsigned attempts = 0;
    constexpr unsigned max_attempts = 24;
    while (attempts < max_attempts && !focus.scope.empty() && focus.scope != "<module>") {
        scopes.push_back({focus.first_line, focus.scope, base});
        VerificationMiss next;
        auto best_layout = base;
        for (const auto layout : pycdc_layouts) {
            if (layout == base || !can_change_scope(layout)) continue;
            if (attempts == max_attempts) break;
            ++attempts;
            scopes.back().layout = layout;
            VerificationMiss rejected;
            if (trial(base, scopes, rejected)) return true;
            if (rejected.first_line > focus.first_line && rejected.first_line > next.first_line) {
                next = std::move(rejected);
                best_layout = layout;
                if (!different_misses) break;
            }
        }
        if (best_layout == base) return false;
        scopes.back().layout = best_layout;
        focus = std::move(next);
    }
    return false;
}

} // namespace nxscriptpp
