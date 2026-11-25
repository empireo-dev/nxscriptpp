#include "master.h"
#include "ipc/protocol.h"
#include "run_observer.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
using namespace nxscriptpp;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
int fake_worker() {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    while (auto payload = ipc::read_message(std::cin)) {
        if (ipc::get_message_type(*payload) == ipc::MessageType::stop) return 0;
        const auto job = ipc::decode_job(*payload);
        const auto name = job.input.stem().string();
        if (name == "normal") std::cerr << std::string(131072, 'd') << '\n';
        std::ofstream(job.input.string() + ".attempts", std::ios::app) << "attempt\n";
        const auto resolved = std::filesystem::path("qa") / (name + ".py");
        if (job.stop_before) {
            require(job.operation == Operation::pack || job.operation == Operation::unpack,
                    "checkpoint requested for standalone command");
            if (name == "recovery_crash") std::_Exit(72);
            const auto stage = name == "obfuscate_crash" ? ProcessingStage::obfuscate :
                name == "encrypt_crash" ? ProcessingStage::encrypt :
                name == "deobfuscate_crash" ? ProcessingStage::deobfuscate : ProcessingStage::uncompyle6;
            require(job.stop_before == stage, "wrong checkpoint stage");
            auto relative = resolved; relative.replace_extension(".pyc");
            std::filesystem::create_directories((job.failed_root / relative).parent_path());
            std::ofstream(job.failed_root / relative) << "checkpoint";
            ipc::write_frame(std::cout, ipc::encode_result_frame({job.id,
                ipc::Failure{ipc::FailureStage::processing, "recovered checkpoint", stage}, 0,
                resolved, (job.failed_root / relative).lexically_relative(job.output_root)}));
            continue;
        }
        if (name == "recover" || name == "verify_recover" || name == "fallback_crash" || name == "recovery_crash") {
            ipc::write_frame(std::cout, ipc::encode_progress_frame({job.id,
                job.force_uncompyle6 ? ProcessingStage::uncompyle6 :
                name == "verify_recover" ? ProcessingStage::verify_pycdc : ProcessingStage::pycdc,
                resolved}));
            // Simulate an abrupt process death: no destructors or final result.
            if (!job.force_uncompyle6 || name == "fallback_crash" || name == "recovery_crash") std::_Exit(71);
        } else if (name == "obfuscate_crash" || name == "encrypt_crash" ||
                   name == "deobfuscate_crash" || name == "first_stage_crash") {
            const auto stage = name == "obfuscate_crash" ? ProcessingStage::obfuscate :
                name == "encrypt_crash" ? ProcessingStage::encrypt :
                name == "deobfuscate_crash" ? ProcessingStage::deobfuscate :
                job.operation == Operation::pack ? ProcessingStage::compile : ProcessingStage::decrypt;
            ipc::write_frame(std::cout, ipc::encode_progress_frame({job.id, stage, resolved}));
            std::_Exit(71);
        } else {
            require(!job.force_uncompyle6, "retry flag leaked to another job");
        }
        ipc::write_frame(std::cout, ipc::encode_progress_frame({job.id, DecompileStage::complete}));
        ipc::write_frame(std::cout, ipc::encode_result_frame({job.id, std::nullopt}));
    }
    return 0;
}
void check(const std::filesystem::path& root, Operation operation,
           std::initializer_list<const char*> names) {
    const auto extension = operation == Operation::decompile ? ".pyc" : operation == Operation::unpack ? ".enc" : ".py";
    std::filesystem::create_directories(root / "in");
    for (const auto* name : names)
        std::ofstream(root / "in" / (std::string(name) + extension)) << "fixture";
    Options options; options.operation = operation;
    options.input = root / "in"; options.output = root / "out";
    struct Observer : RunObserver {
        std::size_t completions=0, bytes=0;
        bool started=false, stopped=false, finished=false;
        void start(boost::asio::io_context&,const RunStatistics&) noexcept override { started=true; }
        void completed(const RunStatistics&,std::optional<std::size_t>,bool) noexcept override { ++completions; }
        void diagnostic(std::size_t,std::string_view text) noexcept override { bytes+=text.size(); }
        void stop() noexcept override { stopped=true; }
        void finish(const RunStatistics&) noexcept override { finished=true; }
    } observer;
    Master master(options, 1); master.init_workers(1); master.run(&observer);
    require(observer.started && observer.stopped && observer.finished && observer.completions==names.size(),"observer lifecycle lost events");
    if(operation==Operation::decompile) require(observer.bytes>=131072,"worker diagnostics were blocked or dropped");
    require(master.get_results().size() == names.size(), "lost or duplicate job results");
    require(master.get_core_count() == 1, "replacement exceeded worker cap");
    const auto& stats = master.get_statistics();
    require(stats.get_counts().completed == names.size() && stats.get_workers()[0].counts.completed == names.size(),
            "retries double counted statistics");
    require(stats.get_counts().failed == stats.get_errors().size() && !stats.get_running() &&
            !stats.get_workers()[0].current_job && stats.get_counts().get_average_ms().has_value(), "incomplete final statistics");
    for (const auto& job : master.get_jobs()) {
        const auto name = job.path.stem().string();
        const auto* result = static_cast<const ipc::ResultWire*>(nullptr);
        for (const auto& item : master.get_results()) if (item.id == job.id) {
            require(!result, "duplicate job result"); result = &item;
        }
        require(result, "missing result");
        const bool fast_crash = name == "recover" || name == "verify_recover" || name == "fallback_crash" || name == "recovery_crash";
        const bool terminal = name == "fallback_crash" || name == "recovery_crash" ||
            name == "obfuscate_crash" || name == "encrypt_crash" || name == "deobfuscate_crash" || name == "first_stage_crash";
        require(result->failure.has_value() == terminal, "incorrect recovery outcome");
        require(job.force_uncompyle6 == fast_crash, "incorrect backend retry flag");
        const bool checkpoint = terminal && operation != Operation::decompile && name != "first_stage_crash";
        require(job.stop_before.has_value() == checkpoint, "incorrect checkpoint retry");
        const bool saved = checkpoint && name != "recovery_crash";
        require(!result->artifact_path.empty() == saved, "lost or invented artifact");
        if (saved) {
            require(std::filesystem::is_regular_file(root / "out" / result->artifact_path), "checkpoint wasn't published");
            require(result->failure->stage == ipc::FailureStage::communication &&
                    result->failure->processing_stage == job.stop_before, "crash metadata replaced by recovery metadata");
            require(result->output_path == std::filesystem::path("qa") / (name + ".py"), "lost resolved crash path");
        }
        unsigned attempts = 0; std::string line;
        std::ifstream log(job.path.string() + ".attempts"); while (std::getline(log, line)) ++attempts;
        const unsigned expected = checkpoint ? (fast_crash ? 3 : 2) : fast_crash ? 2 : 1;
        require(attempts == expected, "unbounded retry or skipped recovery");
    }
}
}
int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == worker_mode_argument) return fake_worker();
    const auto root = std::filesystem::temp_directory_path() / ("nxscriptpp-recovery-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        check(root / "standalone", Operation::decompile, {"recover", "verify_recover", "normal", "fallback_crash", "after"});
        check(root / "unpack", Operation::unpack, {"recover", "verify_recover", "fallback_crash", "recovery_crash", "deobfuscate_crash", "first_stage_crash", "after"});
        check(root / "pack", Operation::pack, {"obfuscate_crash", "encrypt_crash", "first_stage_crash", "after"});
        std::filesystem::remove_all(root);
        std::cout << "Process restart, forced fallback, bounded retries and queue continuation passed\n";
    } catch (const std::exception& error) {
        std::filesystem::remove_all(root);
        std::cerr << error.what() << '\n'; return 1;
    }
}
