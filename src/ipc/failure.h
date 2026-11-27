#pragma once

#include "processing_stage.h"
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
    ProcessingStage processing_stage = ProcessingStage::complete;
    FailureKind kind = FailureKind::failed;
};

} // namespace nxscriptpp::ipc
