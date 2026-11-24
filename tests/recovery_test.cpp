#include "master.h"
#include "ipc/protocol.h"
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
        if (name == "recover" || name == "fallback_crash") {
            ipc::write_frame(std::cout, ipc::encode_progress_frame({job.id,
                job.force_uncompyle6 ? DecompileStage::uncompyle6 : DecompileStage::pycdc}));
            // Simulate an abrupt process death: no destructors or final result.
            if (!job.force_uncompyle6 || name == "fallback_crash") std::_Exit(71);
        } else {
            require(!job.force_uncompyle6, "retry flag leaked to another job");
        }
        ipc::write_frame(std::cout, ipc::encode_progress_frame({job.id, DecompileStage::complete}));
        ipc::write_frame(std::cout, ipc::encode_result_frame({job.id, std::nullopt}));
    }
    return 0;
}
}
int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == worker_mode_argument) return fake_worker();
    const auto root = std::filesystem::temp_directory_path() / ("nxscriptpp-recovery-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        std::filesystem::create_directories(root / "in");
        for (const auto* name : {"recover", "normal", "fallback_crash", "after"})
            std::ofstream(root / "in" / (std::string(name) + ".pyc")) << "fixture";
        Options options;
        options.operation = Operation::decompile;
        options.input = root / "in"; options.output = root / "out";
        Master master(options, 1);
        master.init_workers(1);
        master.run();
        require(master.get_results().size() == 4, "lost or duplicate job results");
        require(master.get_core_count() == 1, "replacement exceeded worker cap");
        for (const auto& job : master.get_jobs()) {
            const auto name = job.path.stem().string();
            const ipc::ResultWire* result = nullptr;
            for (const auto& item : master.get_results()) if (item.id == job.id) {
                require(!result, "duplicate job result"); result = &item;
            }
            require(result, "missing result");
            require(result->failure.has_value() == (name == "fallback_crash"), "incorrect recovery outcome");
            require(job.force_uncompyle6 == (name == "recover" || name == "fallback_crash"), "incorrect backend retry flag");
        }
        std::filesystem::remove_all(root);
        std::cout << "Process restart, forced fallback, bounded retries and queue continuation passed\n";
    } catch (const std::exception& error) {
        std::filesystem::remove_all(root);
        std::cerr << error.what() << '\n'; return 1;
    }
}
