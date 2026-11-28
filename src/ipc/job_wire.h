#pragma once

#include "operation.h"
#include "processing_stage.h"

#include <cstdint>
#include <filesystem>
#include <optional>

namespace nxscriptpp::ipc {

struct JobWire {
    std::uint64_t id;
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
    // Decoded archive entry bytes follow the job frame as a separate payload.
    std::optional<std::uint32_t> archive_payload_size;
};

} // namespace nxscriptpp::ipc
