#pragma once

#include "ipc/result_wire.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <vector>

namespace nxscriptpp {

struct CompletionStatistics {
    std::size_t completed = 0;
    std::size_t good = 0;
    std::size_t failed = 0;
    std::size_t skipped = 0;
    std::size_t unverified = 0; // Subset of failed.
    std::size_t timed_jobs = 0;
    std::chrono::microseconds processing_time{};

    std::optional<double> get_average_ms() const noexcept {
        if (!timed_jobs) return {};
        return processing_time.count() / (1000.0 * timed_jobs);
    }
};

struct WorkerStatistics {
    CompletionStatistics counts;
    std::optional<std::uint64_t> current_job;
    std::filesystem::path input_path;
    std::filesystem::path output_path;
    std::filesystem::path current_file;
    ProcessingStage stage = ProcessingStage::complete;
    std::size_t restarts = 0;
};

struct ErrorRecord {
    std::uint64_t job_id;
    std::optional<std::size_t> worker_id;
    std::filesystem::path input_path;
    std::filesystem::path output_path;
    std::filesystem::path artifact_path;
    ipc::Failure failure;
};

// Written and read on the master's Asio thread. No renderer or IPC dependency
// beyond the completed result schema; explicit times keep ETA deterministic.
class RunStatistics {
public:
    using Clock = std::chrono::steady_clock;
    explicit RunStatistics(std::size_t total = 0) : _total(total) {}

    std::size_t get_total() const noexcept { return _total; }
    const CompletionStatistics& get_counts() const noexcept { return _counts; }
    std::size_t get_count(Decompiler backend) const noexcept {
        return _decompiler_counts[static_cast<std::size_t>(backend)];
    }
    std::size_t get_count(VerificationStage tier) const noexcept {
        return _verification_counts[static_cast<std::size_t>(tier)];
    }
    const std::vector<WorkerStatistics>& get_workers() const noexcept { return _workers; }
    const std::map<ProcessingStage, std::size_t>& get_failures_by_stage() const noexcept { return _failures_by_stage; }
    const std::map<std::filesystem::path, CompletionStatistics>& get_folders() const noexcept { return _folders; }
    const CompletionStatistics& get_root() const noexcept { return _root; }
    std::size_t get_unresolved_failures() const noexcept { return _unresolved; }
    const std::vector<ErrorRecord>& get_errors() const noexcept { return _errors; }
    std::size_t get_restarts() const noexcept { return _restarts; }
    bool get_running() const noexcept { return _started && !_finished; }
    double get_progress() const noexcept { return _total ? double(_counts.completed) / _total : 1.0; }

    Clock::duration get_elapsed(Clock::time_point now = Clock::now()) const noexcept {
        return _started ? _finished.value_or(now) - *_started : Clock::duration{};
    }
    std::optional<std::chrono::seconds> get_eta(Clock::time_point now = Clock::now()) const {
        if (_finished || _counts.completed == _total) return std::chrono::seconds{0};
        if (!_started) return {};
        // Sample elapsed wall time, including seconds with no completed files.
        // This matches npkextpp's rate estimator, with a two-minute window.
        if (now - _eta_samples.back().at >= std::chrono::seconds{1}) {
            _eta_samples.push_back({now, _counts.completed});
            const auto age = [&](const EtaSample& sample) {
                return std::chrono::duration<double>(now - sample.at).count();
            };
            // Keep one baseline immediately preceding the window.
            while (_eta_samples.size() > 2 && age(_eta_samples[1]) > 120)
                _eta_samples.pop_front();
            double work = 0, seconds = 0;
            for (std::size_t i = 1; i < _eta_samples.size(); ++i) {
                const auto fresh = std::max(0.0, 1.0 - age(_eta_samples[i]) / 120.0);
                const auto weight = fresh * fresh;
                work += weight * (_eta_samples[i].completed - _eta_samples[i - 1].completed);
                seconds += weight * std::chrono::duration<double>(_eta_samples[i].at - _eta_samples[i - 1].at).count();
            }
            _eta_rate = seconds > 0 ? work / seconds : 0;
        }
        if (_counts.completed < 5 || now - *_started < std::chrono::seconds{1} || _eta_rate <= 0) return {};
        return std::chrono::seconds{static_cast<long long>(std::ceil((_total - _counts.completed) / _eta_rate))};
    }

    void set_worker_count(std::size_t count) { _workers.resize(count); _job_started.resize(count); }
    void start(Clock::time_point now = Clock::now()) {
        _started = now;
        _eta_samples.clear();
        _eta_samples.push_back({now, _counts.completed});
        _eta_rate = 0;
    }
    void finish(Clock::time_point now = Clock::now()) { _finished = now; }
    void begin_job(std::size_t worker, std::uint64_t job, const std::filesystem::path& input,
                   const std::filesystem::path& output, Clock::time_point now = Clock::now()) {
        auto& state = _workers.at(worker);
        state.current_job = job; state.input_path = input; state.output_path = output;
        state.stage = ProcessingStage::read;
        state.current_file = input;
        _job_started.at(worker) = now;
    }
    void update_progress(std::size_t worker, ProcessingStage stage, const std::filesystem::path& output,
                         const std::filesystem::path& display = {}) {
        auto& state = _workers.at(worker); state.stage = stage;
        if (!output.empty()) state.output_path = output;
        state.current_file = stage == ProcessingStage::read ? state.input_path :
            !display.empty() ? display : !output.empty() ? output : state.input_path;
    }
    void record_restart(std::size_t worker) { ++_workers.at(worker).restarts; ++_restarts; }
    void complete(std::optional<std::size_t> worker, const std::filesystem::path& input,
                  const ipc::ResultWire& result, Clock::time_point now = Clock::now()) {
        std::chrono::microseconds duration{};
        auto output = result.output_path;
        if (worker) {
            auto& state = _workers.at(*worker);
            duration = std::chrono::duration_cast<std::chrono::microseconds>(now - _job_started.at(*worker));
            if (output.empty()) output = state.output_path;
            accumulate(state.counts, result, duration);
            state.current_job.reset(); state.input_path.clear(); state.output_path.clear();
            state.current_file.clear();
            state.stage = ProcessingStage::complete;
        }
        accumulate(_counts, result, duration, worker.has_value());
        if (result.decompilation && !result.failure && !result.skipped) {
            ++_decompiler_counts[static_cast<std::size_t>(result.decompilation->backend)];
            ++_verification_counts[static_cast<std::size_t>(result.decompilation->tier)];
        }
        if (output.empty()) {
            if (result.failure) ++_unresolved;
        } else if (output.parent_path().empty()) {
            accumulate(_root, result, duration, worker.has_value());
        } else {
            accumulate(_folders[*output.begin()], result, duration, worker.has_value());
        }
        if (result.failure) {
            ++_failures_by_stage[result.failure->processing_stage];
            _errors.push_back({result.id, worker, input, output, result.artifact_path, *result.failure});
        }
    }

private:
    static void accumulate(CompletionStatistics& counts, const ipc::ResultWire& result,
                           std::chrono::microseconds duration, bool timed = true) {
        ++counts.completed; counts.processing_time += duration;
        if (timed) ++counts.timed_jobs;
        if (result.failure) {
            ++counts.failed;
            if (result.failure->kind == FailureKind::unverified) ++counts.unverified;
        } else if (result.skipped) ++counts.skipped;
        else ++counts.good;
    }
    std::size_t _total;
    CompletionStatistics _counts, _root;
    std::array<std::size_t, 2> _decompiler_counts{};
    std::array<std::size_t, 3> _verification_counts{};
    std::vector<WorkerStatistics> _workers;
    std::vector<Clock::time_point> _job_started;
    std::map<ProcessingStage, std::size_t> _failures_by_stage;
    std::map<std::filesystem::path, CompletionStatistics> _folders;
    std::size_t _unresolved = 0, _restarts = 0;
    std::vector<ErrorRecord> _errors;
    std::optional<Clock::time_point> _started, _finished;
    struct EtaSample { Clock::time_point at; std::size_t completed; };
    // Mutable observation cache: get_eta() samples at most once per second.
    mutable std::deque<EtaSample> _eta_samples;
    mutable double _eta_rate = 0;
};
} // namespace nxscriptpp
