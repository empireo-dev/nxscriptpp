#include "statistics.h"
#include <iostream>
#include <stdexcept>
using namespace nxscriptpp;
using namespace std::chrono_literals;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
int main() {
    try {
        RunStatistics s(10); s.set_worker_count(2);
        const RunStatistics::Clock::time_point t{};
        require(!s.get_counts().get_average_ms() && !s.get_eta(t), "premature averages/ETA");
        s.start(t);
        s.begin_job(0,0,"input/hash.enc",{},t);
        s.update_progress(0,ProcessingStage::pycdc,"z/file.py");
        s.record_restart(0);
        s.update_progress(0,ProcessingStage::uncompyle6,{});
        require(s.get_workers()[0].current_job==0 && s.get_workers()[0].output_path=="z/file.py", "retry lost current job/path");
        s.complete(0,"input/hash.enc",{0,{},100,"z/file.py"},t+2s);
        require(s.get_counts().completed==1 && *s.get_workers()[0].counts.get_average_ms()==2000 && s.get_restarts()==1,"retry double counted or timing ignored");
        require(!s.get_workers()[0].current_job && s.get_workers()[0].input_path.empty(),"idle worker shows stale file");
        s.begin_job(1,1,"bad.enc",{},t+2s);
        s.complete(1,"bad.enc",{1,ipc::Failure{ipc::FailureStage::communication,"crash",ProcessingStage::decrypt}},t+3s);
        s.begin_job(0,2,"a.pyc","a.py",t+3s);
        s.complete(0,"a.pyc",{2,{},0,"a.py",{},true},t+4s);
        s.begin_job(1,3,"b.enc",{},t+3s);
        s.complete(1,"b.enc",{3,ipc::Failure{ipc::FailureStage::processing,"rejected",ProcessingStage::verify_uncompyle6,FailureKind::unverified},0,"a/b.py","_unverified/a/b.py"},t+5s);
        s.begin_job(0,4,"c.pyc","c.py",t+4s);
        s.complete(0,"c.pyc",{4,{},0,"c.py"},t+6s);
        require(s.get_counts().completed==5 && s.get_counts().good==2 && s.get_counts().skipped==1 && s.get_counts().failed==2 && s.get_counts().unverified==1,"global categories overlap");
        require(s.get_root().completed==2 && s.get_root().skipped==1 && s.get_unresolved_failures()==1 && s.get_folders().begin()->first=="a", "folder grouping/order wrong");
        require(s.get_errors().size()==2 && s.get_errors()[0].failure.stage==ipc::FailureStage::communication && s.get_errors()[1].artifact_path=="_unverified/a/b.py", "error detail lost");
        require(s.get_failures_by_stage().at(ProcessingStage::decrypt)==1 && s.get_progress()==0.5,"failure/progress totals wrong");
        require(s.get_eta(t+6s)==5s && !s.get_eta(t+40s),"ETA sampling/stale window wrong");
        s.finish(t+7s);
        require(!s.get_running() && s.get_elapsed(t+20s)==7s && s.get_eta(t+20s)==0s,"finished clock keeps running");
        RunStatistics empty;empty.start(t);empty.finish(t);
        require(empty.get_progress()==1 && empty.get_eta(t)==0s,"empty run incomplete");
        std::cout << "Statistics, retry timing, folder categories and ETA passed\n";
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
