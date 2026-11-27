#pragma once
#include "statistics.h"
namespace nxscriptpp::ui {
// Only displayed timings are sampled. Counts, file names and progress stay live.
struct DisplayTimings {
    std::optional<double> average_ms;
    std::vector<std::optional<double>> worker_average_ms;
    std::optional<std::chrono::seconds> eta;

    void sample(const RunStatistics& stats, RunStatistics::Clock::time_point now = RunStatistics::Clock::now(),
                bool force = false) {
        if (!force && _last_sample && now - *_last_sample < std::chrono::seconds{1}) return;
        average_ms = stats.get_counts().get_average_ms();
        eta = stats.get_eta(now);
        worker_average_ms.clear();
        for (const auto& worker : stats.get_workers())
            worker_average_ms.push_back(worker.counts.get_average_ms());
        _last_sample = now;
    }
private:
    std::optional<RunStatistics::Clock::time_point> _last_sample;
};
}
