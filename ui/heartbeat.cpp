#include "heartbeat.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace nxscriptpp::ui {
namespace {
constexpr std::array<std::string_view,8> symbols{"·","∙","•","●","⬤","●","•","∙"};
constexpr std::array<unsigned,8> weights{3,2,2,1,2,2,3,4};
constexpr std::array<Color,5> colors{Color::dark_green,Color::turquoise,Color::bright_green,Color::green,Color::dark_green};
constexpr std::array<unsigned,5> color_weights{3,2,2,3,4};
template<std::size_t N>
std::size_t phase(long double time, long double cycle, const std::array<unsigned,N>& schedule) {
    unsigned sum=0; for(auto weight:schedule) sum+=weight;
    const auto position=std::fmod(time,cycle)/cycle*sum;
    unsigned end=0;
    for(std::size_t i=0;i<N;++i) { end+=schedule[i]; if(position<end) return i; }
    return N-1;
}
}
HeartbeatUI::HeartbeatUI(std::uint32_t seed, Now now) : _now(std::move(now)) {
    seed ^= seed >> 16; seed *= 0x7feb352dU; seed ^= seed >> 15;
    _time=(seed%42000)/1000.0L;
}
void HeartbeatUI::advance_time(Time steps) {
    if(!_running) return;
    if(_skipped && _now()-*_skipped>=std::chrono::milliseconds{450}) {
        _skipped.reset();
        // Start at the largest size, then resume from there on this advance.
        _time=std::floor(_time/_cycle)*_cycle + _cycle*(9.0L/19);
    }
    _time+=steps;
}
void HeartbeatUI::calibrate_time(Time duration) {
    duration=std::clamp<Time>(duration,1,4096);
    _time=_time/_cycle*duration;
    _cycle=duration;
}
void HeartbeatUI::skip_beat() {
    if(!_running || _skipped) return;
    _skip_initial=symbol(); _skipped=_now();
}
std::string_view HeartbeatUI::symbol() const {
    if(!_running) return "○";
    if(_skipped) {
        const auto elapsed=_now()-*_skipped;
        if(elapsed<std::chrono::milliseconds{60}) return _skip_initial;
        if(elapsed<std::chrono::milliseconds{180}) return "·";
        return "⬤"; // Remains at recovery until the next advance.
    }
    return symbols[phase(_time,_cycle,weights)];
}
Color HeartbeatUI::color() const {
    if(!_running) return Color::dim;
    if(_skipped) {
        const auto elapsed=_now()-*_skipped;
        if(elapsed<std::chrono::milliseconds{180}) return Color::red;
        if(elapsed<std::chrono::milliseconds{450}) return Color::bright_red;
        return Color::bright_green;
    }
    return colors[phase(_time,_cycle*1.4L,color_weights)];
}
}
