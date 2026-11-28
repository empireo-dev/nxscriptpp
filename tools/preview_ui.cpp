// A small simulated workload for checking layout and worker indicators without game data.
#include "ui/dashboard.h"
#include <boost/asio/steady_timer.hpp>
#include <functional>
#include <iostream>
int main() {
    using namespace nxscriptpp;
    boost::asio::io_context context;
    RunStatistics stats(96);stats.set_worker_count(3);stats.start();
    ui::Dashboard dashboard;dashboard.start(context,stats);
    boost::asio::steady_timer timer(context);
    std::size_t next=0,tick=0;
    const auto begin=[&](std::size_t worker) {
        if(next==stats.get_total()) return;
        const auto path=std::filesystem::path(next%3==0?"ui":next%3==1?"engine":"world")/
            ("script_"+std::to_string(next)+".py");
        stats.begin_job(worker,next,"scripts/"+std::to_string(next)+".enc",path);
        stats.update_progress(worker,ProcessingStage::pycdc,path);++next;
    };
    for(std::size_t worker=0;worker<3;++worker) begin(worker);
    std::function<void()> advance;
    advance=[&] {
        timer.expires_after(std::chrono::milliseconds{40});
        timer.async_wait([&](const boost::system::error_code& error) {
            if(error) return;
            ++tick;
            for(std::size_t worker=0;worker<3;++worker) {
                const auto state=stats.get_workers()[worker];
                if(!state.current_job || tick%(worker+2)) continue;
                const auto id=*state.current_job;
                ipc::ResultWire result{id,{},0,state.output_path};
                if(id%19==0) {
                    result.failure=ipc::Failure{ipc::FailureStage::processing,"Preview: neither decompiler candidate passed verification",
                        ProcessingStage::verify_uncompyle6,FailureKind::unverified};
                    result.artifact_path=std::filesystem::path("_unverified")/state.output_path;
                } else if(id%13==0) result.skipped=true;
                else result.decompilation = Decompilation{
                    id % 5 ? Decompiler::pycdc : Decompiler::uncompyle6,
                    static_cast<VerificationStage>(id % 3)};
                stats.complete(worker,state.input_path,result);
                dashboard.completed(stats,worker,result.failure.has_value());
                begin(worker);
            }
            if(stats.get_counts().completed==stats.get_total()) {
                stats.finish();dashboard.stop();
            } else advance();
        });
    };
    advance();context.run();
    dashboard.finish(stats);
}
