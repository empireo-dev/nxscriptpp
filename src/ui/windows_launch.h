#pragma once

#include "../options.h"

namespace nxscriptpp::ui {

Options parse_windows_arguments(int argc, char** argv);

class WindowsLaunch {
public:
    WindowsLaunch();
    ~WindowsLaunch();

    std::optional<Options> unpack_options(int argc);

private:
    bool _owns_console = false;
    bool _pause = false;
};

} // namespace nxscriptpp::ui
