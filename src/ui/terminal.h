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
    void restore() noexcept;
    bool present(const std::vector<std::string>& lines, bool final, TerminalSize rendered_size);
private:
    bool _interactive=false, _unicode=false, _color=false;
    void leave_live() noexcept;
    bool _alternate = false;
    TerminalSize _previous_size{};
#ifdef _WIN32
    unsigned long _old_mode=0;
    unsigned _old_codepage=0;
    bool _restore=false;
#endif
};
}
