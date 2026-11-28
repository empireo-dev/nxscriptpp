#pragma once

#include "processing_stage.h"
#include <optional>
#include <cstdint>
#include <filesystem>

namespace nxscriptpp {

struct JobItem {
    std::uint64_t id;
    std::filesystem::path path;
    bool force_uncompyle6 = false;
    std::optional<ProcessingStage> stop_before;
    std::filesystem::path input_root;
    std::optional<std::filesystem::path> script_path;
};

} // namespace nxscriptpp
