#pragma once

#include "operation.h"

#include <filesystem>
#include <optional>
#include <vector>

namespace nxscriptpp {

inline constexpr char worker_mode_argument[] =
    "--WKVpBhpgzKish8Nn2g35OzA2Udan0q58";


struct Options {
    std::optional<Operation> operation;
    std::filesystem::path input;
    std::filesystem::path output;
    bool overwrite = false;
    std::optional<std::filesystem::path> script_path;
    bool is_worker = false;
    std::vector<std::filesystem::path> additional_inputs;
    std::optional<std::filesystem::path> install;
};

Options parse_arguments(int argc, char** argv);

void validate_arguments(const Options& options, int argc);
bool packs_into_archive(const Options& options);

} // namespace nxscriptpp
