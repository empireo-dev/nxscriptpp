#pragma once

#include "failure.h"

#include <cstdint>
#include <optional>

namespace nxscriptpp::ipc {

struct ResultWire {
    std::uint64_t id;
    // No failure means success.
    std::optional<Failure> failure;
    std::uint64_t duration_us = 0;
};

} // namespace nxscriptpp::ipc
