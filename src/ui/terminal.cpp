#include "terminal.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif
namespace nxscriptpp::ui {
Terminal::Terminal() {
#ifdef _WIN32
    auto handle=GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    if(GetConsoleMode(handle,&mode) && SetConsoleMode(handle,mode|ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
        _interactive=true;_old_mode=mode;_old_codepage=GetConsoleOutputCP();_restore=true;
        _unicode=SetConsoleOutputCP(CP_UTF8)!=0;
    }
#else
    const auto* term=std::getenv("TERM");
    _interactive=isatty(STDOUT_FILENO) && term && *term && std::string_view(term)!="dumb";
    const auto* locale=std::getenv("LC_ALL");
    if(!locale || !*locale) locale=std::getenv("LC_CTYPE");
    if(!locale || !*locale) locale=std::getenv("LANG");
    _unicode=locale && (std::string_view(locale).find("UTF-8")!=std::string_view::npos ||
                       std::string_view(locale).find("utf8")!=std::string_view::npos);
#endif
    _color=_interactive && !std::getenv("NO_COLOR");
}
Terminal::~Terminal() { restore(); }
void Terminal::leave_live() noexcept {
    if (!_alternate) return;
    try { std::cout << "\x1b[0m\x1b[?25h\x1b[?1049l" << std::flush; } catch (...) {}
    _alternate = false;
}
void Terminal::restore() noexcept {
    leave_live();
#ifdef _WIN32
    if (_restore) {
        SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), _old_mode);
        SetConsoleOutputCP(_old_codepage);
        _restore = false;
    }
#endif
}
TerminalSize Terminal::get_size() const noexcept {
    TerminalSize size;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if(GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE),&info)) {
        size.width=info.srWindow.Right-info.srWindow.Left+1;
        size.height=info.srWindow.Bottom-info.srWindow.Top+1;
    }
#else
    winsize value{};
    if(ioctl(STDOUT_FILENO,TIOCGWINSZ,&value)==0) {
        if(value.ws_col) size.width=value.ws_col;
        if(value.ws_row) size.height=value.ws_row;
    }
#endif
    size.width=std::clamp<std::size_t>(size.width,4,500);
    size.height=std::max<std::size_t>(2,size.height);
    return size;
}
bool Terminal::present(const std::vector<std::string>& lines, bool final, TerminalSize rendered_size) {
    if (!_interactive && !final) return false;
    std::string output;
    if (final) {
        leave_live();
        for (const auto& line : lines) { output += line; output += '\n'; }
    } else {
        const auto size = get_size();
        // A resize can land between DOM rendering and this write. Dropping that
        // obsolete frame prevents its wider rows from wrapping and scrolling.
        if (size.width != rendered_size.width || size.height != rendered_size.height) return false;
        const bool resized = size.width != _previous_size.width || size.height != _previous_size.height;
        if (!_alternate) {
#ifdef _WIN32
            // The console viewport may be parked in scrollback. Bring it to the
            // current cursor before entering the alternate screen.
            const auto console = GetStdHandle(STD_OUTPUT_HANDLE);
            CONSOLE_SCREEN_BUFFER_INFO info;
            if (GetConsoleScreenBufferInfo(console, &info))
                SetConsoleCursorPosition(console, info.dwCursorPosition);
#endif
            output += "\x1b[?1049h\x1b[?25l\x1b[2J";
            _alternate = true;
        } else if (resized) {
            output += "\x1b[2J";
        }
        output += "\x1b[H";
        const auto rows = std::min(lines.size(), size.height - 1);
        for (std::size_t i = 0; i < rows; ++i) {
            if (i) output += "\r\n";
            output += "\x1b[2K";
            output += lines[i];
        }
        output += "\x1b[J";
        _previous_size = size;
    }
    std::cout << output << std::flush;
    return static_cast<bool>(std::cout);
}
}
