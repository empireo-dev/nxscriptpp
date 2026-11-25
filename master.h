#pragma once

#include "job_item.h"
#include "ipc/result_wire.h"
#include "options.h"
#include "statistics.h"

#include <boost/asio/io_context.hpp>
#include <boost/asio/awaitable.hpp>

#include <cstddef>
#include <memory>
#include <vector>

namespace nxscriptpp {

class Master {
public:
    Master(Options options, std::size_t max_core_count);
    ~Master();

    void init_workers(std::size_t count);
    void run();

    const std::vector<JobItem>& get_jobs() const noexcept;
    std::size_t get_max_core_count() const noexcept;
    std::size_t get_core_count() const noexcept;
    const std::vector<ipc::ResultWire>& get_results() const noexcept;
    const RunStatistics& get_statistics() const noexcept;

private:
    struct WorkerSlot;
    boost::asio::awaitable<void> dispatch_worker(WorkerSlot& worker);
    void record_result(ipc::ResultWire result, std::optional<std::size_t> worker);

    Options _options;
    const std::size_t _max_core_count;
    std::vector<JobItem> _jobs;
    boost::asio::io_context _io_context{1};
    std::vector<std::unique_ptr<WorkerSlot>> _workers;
    bool _workers_initialized = false;
    bool _run_started = false;
    std::size_t _next_job = 0;
    std::vector<ipc::ResultWire> _results;
    RunStatistics _statistics;
    std::filesystem::path _failed_root;
    std::filesystem::path _unverified_root;
};

} // namespace nxscriptpp
