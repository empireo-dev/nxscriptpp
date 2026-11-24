#pragma once
#include <functional>
#include <cstdint>
namespace nxscriptpp {
enum class DecompileStage : std::uint8_t { pycdc, uncompyle6, complete };
using DecompileProgress = std::function<void(DecompileStage)>;
}
