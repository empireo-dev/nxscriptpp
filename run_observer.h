#pragma once
#include "statistics.h"
#include <boost/asio/io_context.hpp>
#include <string_view>
namespace nxscriptpp {
// Notifications run on the master's event-loop thread. Observers must not throw
// or block dispatch; stop() cancels observer work before the loop can drain.
class RunObserver {
public:
    virtual ~RunObserver() = default;
    virtual void start(boost::asio::io_context&, const RunStatistics&) noexcept = 0;
    virtual void completed(const RunStatistics&, std::optional<std::size_t>, bool) noexcept = 0;
    virtual void diagnostic(std::size_t, std::string_view) noexcept = 0;
    virtual void stop() noexcept = 0;
    virtual void finish(const RunStatistics&) noexcept = 0;
};
}
