#include "master.h"
#include "core_count.h"
#include "options.h"
#include "archive/archive_pack.h"
#include "worker/worker_main.h"
#include "ui/dashboard.h"
#ifdef _WIN32
#include "ui/windows_launch.h"
#endif

#include <CLI11.hpp>

#include <algorithm>
#include <exception>
#include <iostream>
#include <thread>
#include <utility>

int main(int argc, char** argv)
{
#ifdef _WIN32
    nxscriptpp::ui::WindowsLaunch launch;
    std::optional<nxscriptpp::Options> mouse_options;
#endif
    try {
#ifdef _WIN32
        mouse_options = launch.unpack_options(argc);
        if (mouse_options) nxscriptpp::validate_arguments(*mouse_options, argc);
        auto options = mouse_options ? std::move(*mouse_options) : nxscriptpp::ui::parse_windows_arguments(argc, argv);
#else
        auto options = nxscriptpp::parse_arguments(argc, argv);
#endif

        // Worker mode entry point
        if (options.is_worker)
            return nxscriptpp::worker_main();

        // Master entry point
        const auto max_core_count = std::max(1u, std::thread::hardware_concurrency());
        nxscriptpp::ui::Dashboard dashboard;
        if (nxscriptpp::packs_into_archive(options))
            return nxscriptpp::pack_into_archive(std::move(options), max_core_count, &dashboard);

        nxscriptpp::Master master{std::move(options), max_core_count};
        const auto core_count = nxscriptpp::eval_core_count(master.get_jobs(), max_core_count);
        master.init_workers(core_count);
        master.run(&dashboard);
        return std::any_of(master.get_results().begin(), master.get_results().end(),
            [](const auto& result) { return result.failure.has_value(); }) ? 1 : 0;
    } 
    
    // Options parsing failed
    catch (const CLI::ParseError& error) {
#ifdef _WIN32
        if (mouse_options) std::cerr << "nxscriptpp: " << error.what() << '\n';
#endif
        return error.get_exit_code();
    } 
    

    catch (const std::exception& error) {
        std::cerr << "nxscriptpp: " << error.what() << '\n';
        return 1;
    }
}
