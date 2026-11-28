#include "windows_launch.h"
#include "../archive/archive_input.h"

#include <boost/process/v2/ext/exe.hpp>
#include <boost/process/v2/pid.hpp>

#include <cstdio>
#include <memory>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

namespace nxscriptpp::ui {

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
        const std::unique_ptr<wchar_t*, decltype(&LocalFree)> arguments(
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
