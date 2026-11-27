#pragma once
#include "run_observer.h"
#include "heartbeat.h"
#include "terminal.h"
#include "timing.h"
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/signal_set.hpp>
#include <memory>
namespace nxscriptpp::ui {
// Pure layout function also used by deterministic tests and preview tooling.
std::vector<std::string> render_dashboard(const RunStatistics&, const std::vector<HeartbeatUI>&,
    std::size_t width, bool unicode, bool color, bool final, const DisplayTimings* timings = nullptr, std::size_t height = 0);
class Dashboard : public RunObserver {
public:
    void start(boost::asio::io_context&,const RunStatistics&) noexcept override;
    void completed(const RunStatistics&,std::optional<std::size_t>,bool) noexcept override;
    void diagnostic(std::size_t,std::string_view) noexcept override;
    void stop() noexcept override;
    void finish(const RunStatistics&) noexcept override;
private:
    void schedule();
    void draw(bool final);
    Terminal _terminal;
    DisplayTimings _timings;
    std::unique_ptr<boost::asio::steady_timer> _timer;
    std::unique_ptr<boost::asio::signal_set> _signals;
    const RunStatistics* _statistics=nullptr;
    std::vector<HeartbeatUI> _hearts;
    std::vector<std::string> _diagnostics;
    HeartbeatUI::Clock::time_point _last_heartbeat_tick;
    bool _stopped=false;
};
}
