#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
namespace nxscriptpp::ui {
enum class Color { dim, dark_green, turquoise, green, bright_green, red, bright_red };
class HeartbeatUI {
public:
    using Time = std::uint64_t;
    using Clock = std::chrono::steady_clock;
    using Now = std::function<Clock::time_point()>;
    explicit HeartbeatUI(std::uint32_t seed, Now now = Clock::now);
    void advance_time(Time steps = 1);
    void calibrate_time(Time cycle_duration);
    void skip_beat();
    void start() noexcept { _running = true; }
    void stop() noexcept { _running = false; }
    std::string_view symbol() const;
    Color color() const;
private:
    Now _now;
    long double _time;
    Time _cycle = 3000; // Milliseconds: one steady three-second loop.
    bool _running = true;
    std::optional<Clock::time_point> _skipped;
    std::string_view _skip_initial;
};
}
