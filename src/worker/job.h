#pragma once

#include "operation.h"
#include "processing_stage.h"

#include <filesystem>
#include <optional>

namespace nxscriptpp {

struct WorkerJob {
    Operation operation;
    std::filesystem::path input;
    std::filesystem::path input_root;
    std::filesystem::path output_root;
    bool overwrite = false;
    std::optional<std::filesystem::path> script_path;
    bool force_uncompyle6 = false;
    std::filesystem::path failed_root;
    std::filesystem::path unverified_root;
    std::optional<ProcessingStage> stop_before;
};

} // namespace nxscriptpp
