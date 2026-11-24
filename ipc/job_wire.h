#pragma once

#include "operation.h"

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
};

} // namespace nxscriptpp::ipc
