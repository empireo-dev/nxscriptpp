#pragma once
#include <cstddef>
#include <string>
#include <vector>
namespace nxscriptpp::ui {
struct TerminalSize { std::size_t width=100,height=24; };
class Terminal {
public:
    Terminal();
    ~Terminal();
    bool get_interactive() const noexcept { return _interactive; }
    bool get_unicode() const noexcept { return _unicode; }
    bool get_color() const noexcept { return _color; }
    TerminalSize get_size() const noexcept;
    void present(const std::vector<std::string>& lines, bool final);
private:
    bool _interactive=false, _unicode=false, _color=false;
    std::size_t _drawn=0;
    TerminalSize _previous_size{};
#ifdef _WIN32
    unsigned long _old_mode=0;
    unsigned _old_codepage=0;
    bool _restore=false;
#endif
};
}
