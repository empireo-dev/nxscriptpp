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
Terminal::~Terminal() {
#ifdef _WIN32
    if(_restore) { SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE),_old_mode);SetConsoleOutputCP(_old_codepage); }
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
void Terminal::present(const std::vector<std::string>& lines,bool final) {
    if(!_interactive && !final) return;
    const auto size=get_size();
    const bool resized=size.width!=_previous_size.width || size.height!=_previous_size.height;
    std::string output;
    // A final report taller than the viewport is printed afresh so every row
    // in scrollback contains final values. Short reports update in place.
    if(resized || (final && _drawn>=size.height)) _drawn=0;
    const auto visible=std::min(_drawn,size.height-1);
    const auto first=_drawn-visible;
    if(visible) output+="\x1b["+std::to_string(visible)+"A\r";
    const auto rows=std::max(_drawn,lines.size());
    for(std::size_t i=first;i<rows;++i) {
        if(_interactive) output+="\r\x1b[2K";
        if(i<lines.size()) output+=lines[i];
        output+='\n';
    }
    std::cout<<output<<std::flush;
    _drawn=rows;_previous_size=size;
}
}
