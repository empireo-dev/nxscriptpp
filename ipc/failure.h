#pragma once

#include <cstdint>
#include <string>

namespace nxscriptpp::ipc {

enum class FailureStage : std::uint8_t {
    processing,
    communication,
};

struct Failure {
    FailureStage stage;
    std::string message;
};

} // namespace nxscriptpp::ipc
