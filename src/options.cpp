#include "options.h"
#include "archive/archive_input.h"
#include "encrypted_script.h"

#include <CLI11.hpp>

#include <algorithm>
#include <cctype>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace nxscriptpp {
namespace {

bool has_preferred_script_path_syntax(std::string_view path)
{
    constexpr std::string_view suffix = ".py";
    if (!path.ends_with(suffix) || path.find('/') == path.npos ||
        path.find_first_of("\\:") != path.npos)
        return false;

    for (;;) {
        const auto slash = path.find('/');
        const auto component = path.substr(0, slash);
        if (component.empty() || component == "." || component == "..")
            return false;
        if (slash == path.npos)
            return component.size() > suffix.size();
        path.remove_prefix(slash + 1);
    }
}

} // namespace

bool packs_into_archive(const Options& options)
{
    return options.operation == Operation::pack && is_npk(options.output) &&
           !std::filesystem::is_directory(options.output);
}

Options parse_arguments(int argc, char** argv)
{
    Options options;
    std::string input;
    std::vector<std::string> batch_inputs;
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
        if (operation == Operation::unpack || operation == Operation::pack) {
            command->add_option("--in", batch_inputs, operation == Operation::unpack
                ? "Input folders, .nxs files, or .npk archives (one type per run)"
                : "Input source folder or .py files")
                ->check(CLI::ExistingPath);
        } else {
            command->add_option("--in", input, operation == Operation::decrypt
                ? "Input .nxs file or directory" : "Input file or directory")
                ->required()->check(CLI::ExistingPath);
        }
        if (operation == Operation::unpack)
            command->add_option("--install", install, "Find script archives in a game installation")
                ->check(CLI::ExistingDirectory);
        command->add_option("--out", output, operation == Operation::pack
            ? "Output directory for .nxs files or existing .npk archive" : "Output directory")->required();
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
    add_command("encrypt", Operation::encrypt, "Encrypt bytecode as NeoX .nxs entries");
    add_command("pack", Operation::pack, "Compile, obfuscate, and encrypt source");

    try {
        app.parse(argc, argv);

        options.input = input;
        if (!batch_inputs.empty()) {
            options.input = batch_inputs.front();
            options.additional_inputs.assign(batch_inputs.begin() + 1, batch_inputs.end());
        }
        if (install) options.install = *install;
        options.output = output;
        if (script_path) {
            options.script_path = *script_path;
        }
        validate_arguments(options, argc);
        // The raw argument preserves separators that filesystem paths normalize.
        if (script_path && !has_preferred_script_path_syntax(*script_path))
            std::cerr << "nxscriptpp: warning: --path should start with a folder name, use forward slashes, "
                         "and end in .py (for example, ui/item.py).\n";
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
            (!single_file || !options.additional_inputs.empty() || (*options.operation != Operation::pack &&
                              *options.operation != Operation::encrypt))) {
            throw CLI::ValidationError("--path", "requires a single input file in pack or encrypt mode");
        }

        const auto output = std::filesystem::weakly_canonical(options.output);
        const bool archive_output = packs_into_archive(options);
        if (archive_output && !std::filesystem::is_regular_file(output))
            throw CLI::ValidationError("--out", "the .npk archive must already exist");
        if (options.operation == Operation::pack && directory && !options.additional_inputs.empty())
            throw CLI::ValidationError("--in", "specify one source folder or a list of .py files");
        const auto validate_input = [&](const std::filesystem::path& path) {
            const auto option = options.install ? "--install" : "--in";
            if (directory != std::filesystem::is_directory(path) ||
                (!directory && (!std::filesystem::is_regular_file(path) || is_npk(path) != is_npk(primary))))
                throw CLI::ValidationError(option, "use only folders, only script files, or only archives");
            const char* expected_extension = nullptr;
            if (options.operation == Operation::decrypt ||
                (options.operation == Operation::unpack && !is_npk(path)))
                expected_extension = encrypted_script_extension;
            else if (archive_output || (options.operation == Operation::pack && !options.additional_inputs.empty()))
                expected_extension = ".py";
            if (!directory && expected_extension) {
                auto extension = path.extension().string();
                std::ranges::transform(extension, extension.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (extension != expected_extension)
                    throw CLI::ValidationError("--in", std::string("expected a ") + expected_extension + " file");
            }
            const auto input = std::filesystem::weakly_canonical(path);
            if (input == output)
                throw CLI::ValidationError("--out", std::string("must differ from ") + option);
            if (!archive_output && !options.install && directory &&
                std::mismatch(input.begin(), input.end(), output.begin(), output.end()).first == input.end())
                throw CLI::ValidationError("--out", "must not be inside the input directory");
        };
        validate_input(primary);
        for (const auto& extra : options.additional_inputs) validate_input(extra);
        if (!archive_output && std::filesystem::exists(output) && !std::filesystem::is_directory(output))
            throw CLI::ValidationError("--out", "must be a directory");
    } catch (const std::filesystem::filesystem_error& error) {
        throw CLI::ValidationError("paths", error.what());
    }
}

} // namespace nxscriptpp
