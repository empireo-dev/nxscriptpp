#include "windows_launch.h"
#include "../archive/archive_input.h"

#include <boost/process/v2/ext/exe.hpp>
#include <boost/process/v2/pid.hpp>

#include <cstdio>
#include <memory>
#include <string_view>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

namespace nxscriptpp::ui {
namespace {
using WideArguments = std::unique_ptr<wchar_t*, decltype(&LocalFree)>;

bool follows_option_boundary(std::wstring_view tail)
{
    if (tail.empty()) return true;
    if (tail.front() != L' ' && tail.front() != L'\t') return false;
    const auto next = tail.find_first_not_of(L" \t");
    return next == tail.npos || tail.substr(next).starts_with(L"--");
}

bool repair_trailing_backslashes(std::wstring& line)
{
    bool quoted = false;
    bool repaired = false;
    std::size_t slashes = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const auto ch = line[i];
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        if (ch == L'"') {
            if (slashes % 2 == 0) {
                quoted = !quoted;
            } else if (quoted && follows_option_boundary(std::wstring_view(line).substr(i + 1))) {
                // A literal quote is invalid in a Windows path. Escape the final
                // backslash so the quote can end the argument.
                line.insert(i, 1, L'\\');
                ++i;
                quoted = false;
                repaired = true;
            }
        }
        slashes = 0;
    }
    return repaired;
}
} // namespace

Options parse_windows_arguments(int argc, char** argv)
{
    std::wstring line(GetCommandLineW());
    if (!repair_trailing_backslashes(line)) return parse_arguments(argc, argv);

    int count = 0;
    const WideArguments arguments(CommandLineToArgvW(line.c_str(), &count), LocalFree);
    if (!arguments) return parse_arguments(argc, argv);
    std::vector<std::string> strings;
    strings.reserve(count);
    for (int i = 0; i < count; ++i)
        strings.push_back(std::filesystem::path(arguments.get()[i]).string());
    std::vector<char*> pointers;
    pointers.reserve(strings.size());
    for (auto& argument : strings) pointers.push_back(argument.data());
    return parse_arguments(count, pointers.data());
}

WindowsLaunch::WindowsLaunch()
{
    DWORD processes[2]{};
    _owns_console = GetConsoleProcessList(processes, 2) == 1;
}

WindowsLaunch::~WindowsLaunch()
{
    DWORD mode;
    if (_pause && GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
        std::fputs("\nPress Enter to close.\n", stdout);
        std::fflush(stdout);
        std::getchar();
    }
}

std::optional<Options> WindowsLaunch::unpack_options(int argc)
{
    if (argc == 1 && !_owns_console) return std::nullopt;

    Options options;
    options.operation = Operation::unpack;
    if (argc > 1) {
        // Explorer passes paths as Unicode. Keep them as native filesystem paths.
        int count = 0;
        const WideArguments arguments(
            CommandLineToArgvW(GetCommandLineW(), &count), LocalFree);
        if (!arguments || count < 2) return std::nullopt;
        for (int i = 1; i < count; ++i) {
            std::filesystem::path path(arguments.get()[i]);
            if (path.empty() || path.native().front() == L'-' || !is_npk(path) ||
                std::filesystem::is_directory(path))
                return std::nullopt;
            if (i == 1) options.input = std::move(path);
            else options.additional_inputs.push_back(std::move(path));
        }
    }

    _pause = _owns_console;
    const auto root = boost::process::v2::ext::exe(boost::process::v2::current_pid()).parent_path();
    if (argc == 1) options.install = root;
    options.output = root / "scripts";
    return options;
}

} // namespace nxscriptpp::ui
