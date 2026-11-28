#pragma once

#include <cstdint>

namespace nxscriptpp {

enum class Decompiler : std::uint8_t { pycdc, uncompyle6 };
enum class VerificationStage : std::uint8_t { exact, normalized, control_flow };

struct Decompilation {
    Decompiler backend;
    VerificationStage tier;
};

} // namespace nxscriptpp
