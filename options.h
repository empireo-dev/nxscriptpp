#pragma once

#include <filesystem>
#include <optional>

namespace nxscriptpp {

inline constexpr char worker_mode_argument[] =
    "--WKVpBhpgzKish8Nn2g35OzA2Udan0q58";

enum class Operation {
    decrypt,
    deobfuscate,
    decompile,
    unpack,
    compile,
    obfuscate,
    encrypt,
    pack,
};

struct Options {
    std::optional<Operation> operation;
    std::filesystem::path input;
    std::filesystem::path output;
    bool overwrite = false;
    std::optional<std::filesystem::path> script_path;
    bool is_worker = false;
};

Options parse_arguments(int argc, char** argv);

void validate_arguments(const Options& options, int argc);

} // namespace nxscriptpp
