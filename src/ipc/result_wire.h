#pragma once

#include "decompilation.h"
#include "failure.h"

#include <cstdint>
#include <optional>
#include <filesystem>

namespace nxscriptpp::ipc {

struct ResultWire {
    std::uint64_t id;
    // No failure means success.
    std::optional<Failure> failure;
    std::uint64_t duration_us = 0;
    std::filesystem::path output_path;
    std::filesystem::path artifact_path;
    bool skipped = false;
    std::optional<Decompilation> decompilation;
};

} // namespace nxscriptpp::ipc
