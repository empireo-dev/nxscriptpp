#pragma once
#include "run_observer.h"
#include "terminal.h"
#include "timing.h"
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/signal_set.hpp>
#include <memory>
namespace nxscriptpp::ui {
class WorkerIndicator {
public:
    void fail() noexcept { _red_frames = 4; }
    bool is_red() const noexcept { return _red_frames != 0; }
    void advance_frame() noexcept { if (_red_frames) --_red_frames; }
private:
    unsigned _red_frames = 0;
};

// Pure layout function also used by deterministic tests and preview tooling.
std::vector<std::string> render_dashboard(const RunStatistics&, const std::vector<WorkerIndicator>&,
    std::size_t width, bool unicode, bool color, bool final, const DisplayTimings* timings = nullptr, std::size_t height = 0);
class Dashboard : public RunObserver {
public:
    void start(boost::asio::io_context&,const RunStatistics&) noexcept override;
    void completed(const RunStatistics&,std::optional<std::size_t>,bool) noexcept override;
    void diagnostic(std::size_t, std::string_view) noexcept override {}
    void stop() noexcept override;
    void finish(const RunStatistics&) noexcept override;
private:
    void cancel() noexcept;
    bool has_red_indicator() const noexcept;
    void schedule();
    void draw(bool final);
    Terminal _terminal;
    DisplayTimings _timings;
    std::unique_ptr<boost::asio::steady_timer> _timer;
    std::unique_ptr<boost::asio::signal_set> _signals;
    const RunStatistics* _statistics=nullptr;
    std::vector<WorkerIndicator> _indicators;
    bool _finishing = false;
    bool _last_frame_red = false;
    bool _stopped=false;
};
}
