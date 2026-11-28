#include "options.h"
#include "archive/archive_input.h"

#include <CLI11.hpp>

#include <algorithm>
#include <optional>
#include <string>

namespace nxscriptpp {

Options parse_arguments(int argc, char** argv)
{
    Options options;
    std::string input;
    std::vector<std::string> unpack_inputs;
    std::optional<std::string> install;
    std::string output;
    std::optional<std::string> script_path;

    CLI::App app{"Tool for encrypting/decrypting and compiling/decompilig NeoX python scripts.", "nxscriptpp"};
    app.require_subcommand(0, 1);
    app.add_flag(worker_mode_argument, options.is_worker)->group("")->disable_flag_override();

    const auto add_command = [&](const char* name, Operation operation,
                                 const char* description) {
        auto* command = app.add_subcommand(name, description);
        command->fallthrough();
        if (operation == Operation::unpack) {
            command->add_option("--in", unpack_inputs, "Input folders, .enc files, or .npk archives (one type per run)")
                ->check(CLI::ExistingPath);
            command->add_option("--install", install, "Find script archives in a game installation")
                ->check(CLI::ExistingDirectory);
        } else {
            command->add_option("--in", input, "Input file or directory")
                ->required()->check(CLI::ExistingPath);
        }
        command->add_option("--out", output, "Output directory")->required();
        command->add_flag("--overwrite", options.overwrite, "Replace existing output files");
        if (operation == Operation::encrypt || operation == Operation::pack)
            command->add_option("--path", script_path, "Embedded source path for single-file input");
        command->callback([&options, operation] { options.operation = operation; });
    };

    add_command("decrypt", Operation::decrypt, "Decrypt entries to NeoX bytecode");
    add_command("deobfuscate", Operation::deobfuscate, "Restore stock Python 2.7 bytecode");
    add_command("decompile", Operation::decompile, "Decompile stock bytecode to source");
    add_command("unpack", Operation::unpack, "Decrypt, deobfuscate, and decompile entries");
    add_command("compile", Operation::compile, "Compile source with CPython 2.7.3");
    add_command("obfuscate", Operation::obfuscate, "Apply NeoX opcode substitution");
    add_command("encrypt", Operation::encrypt, "Encrypt bytecode as NeoX entries");
    add_command("pack", Operation::pack, "Compile, obfuscate, and encrypt source");

    try {
        app.parse(argc, argv);

        options.input = input;
        if (!unpack_inputs.empty()) {
            options.input = unpack_inputs.front();
            options.additional_inputs.assign(unpack_inputs.begin() + 1, unpack_inputs.end());
        }
        if (install) options.install = *install;
        options.output = output;
        if (script_path) {
            options.script_path = *script_path;
        }
        validate_arguments(options, argc);
    } catch (const CLI::ParseError& error) {
        app.exit(error);
        throw;
    }

    return options;
}

void validate_arguments(const Options& options, int argc)
{
    if (options.is_worker) {
        if (argc != 2) throw CLI::ValidationError(worker_mode_argument, "must be the only argument");
        return;
    }

    if (!options.operation) throw CLI::RequiredError("a conversion command");
    if (options.input.empty() && !options.install)
        throw CLI::RequiredError(options.operation == Operation::unpack ? "--in or --install" : "--in");
    if (options.install && !options.input.empty())
        throw CLI::ValidationError("--install", "cannot be used with --in");
    if (options.output.empty()) throw CLI::RequiredError("--out");

    try {
        const auto& primary = options.install ? *options.install : options.input;
        const bool single_file = std::filesystem::is_regular_file(primary);
        const bool directory = std::filesystem::is_directory(primary);
        if (!single_file && !directory) throw CLI::ValidationError("--in", "must be an existing file or directory");
        if (options.script_path &&
            (!single_file || (*options.operation != Operation::pack &&
                              *options.operation != Operation::encrypt))) {
            throw CLI::ValidationError("--path", "requires a single input file in pack or encrypt mode");
        }

        const auto output = std::filesystem::weakly_canonical(options.output);
        const auto validate_input = [&](const std::filesystem::path& path) {
            const auto option = options.install ? "--install" : "--in";
            if (directory != std::filesystem::is_directory(path) ||
                (!directory && (!std::filesystem::is_regular_file(path) || is_npk(path) != is_npk(primary))))
                throw CLI::ValidationError(option, "use only folders, only script files, or only archives");
            const auto input = std::filesystem::weakly_canonical(path);
            if (input == output)
                throw CLI::ValidationError("--out", std::string("must differ from ") + option);
            if (directory && std::mismatch(input.begin(), input.end(), output.begin(), output.end()).first == input.end())
                throw CLI::ValidationError("--out", "must not be inside the input directory");
        };
        validate_input(primary);
        for (const auto& extra : options.additional_inputs) validate_input(extra);
        if (std::filesystem::exists(output) && !std::filesystem::is_directory(output))
            throw CLI::ValidationError("--out", "must be a directory");
    } catch (const std::filesystem::filesystem_error& error) {
        throw CLI::ValidationError("paths", error.what());
    }
}

} // namespace nxscriptpp
