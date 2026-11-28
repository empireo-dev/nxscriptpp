#include "ui/dashboard.h"
#include "ui/text.h"
#include <iostream>
#include <stdexcept>
using namespace nxscriptpp;
using namespace nxscriptpp::ui;
using namespace std::chrono_literals;
void require(bool value,const char* message) {if(!value) throw std::runtime_error(message);}
int main() {
    try {
        RunStatistics::Clock::time_point now{};
        std::vector<WorkerIndicator> indicators(2);
        require(!indicators[0].is_red(), "worker starts red");
        indicators[0].fail();
        indicators[0].advance_frame();
        indicators[0].fail();
        for (int frame = 0; frame < 4; ++frame) {
            require(indicators[0].is_red() && !indicators[1].is_red(), "failure dot has the wrong lifetime or worker");
            indicators[0].advance_frame();
        }
        require(!indicators[0].is_red(), "failure dot outlived four frames");
        require(columns("世界") == 4 && columns("e\xcc\x81")==1,"UTF-8 cell widths wrong");
        require(columns(fit("世界abcdef",5))==5 && fit("abcdef",2,false)=="ab","text truncation wrong");
        require(clean_text("bad\x1b[2J\nname").find('\x1b')==std::string::npos,"terminal injection survived");
        require(clean_text(std::string("\xff",1))=="?","invalid UTF-8 survived");
        RunStatistics stats(80);stats.set_worker_count(2);stats.start(now);
        for(std::size_t i=0;i<70;++i) {
            stats.begin_job(i%2,i,"original.enc",{},now);
            const auto path=std::filesystem::path("folder"+std::to_string(i))/"item.py";
            if(i%3) stats.complete(i%2,"original.enc",{i,{},0,path},now+1s);
            else stats.complete(i%2,"original.enc",{i,ipc::Failure{ipc::FailureStage::processing,"bad \x1b[2J source",ProcessingStage::verify_pycdc},0,path,"_failed/entry.pyc"},now+1s);
        }
        stats.begin_job(0,70,"hash.enc","world/item.py",now);
        stats.update_progress(0,ProcessingStage::pycdc,"world/item.py");
        for(auto width:{3u,18u,40u,55u,72u,100u,180u}) {
            const auto lines=render_dashboard(stats,indicators,width,true,false,true);
            std::string all;
            for(const auto& line:lines) {require(columns(line)<=width,"layout overflow");require(line.find('\x1b')==std::string::npos,"untrusted escape reached frame");all+=line;}
            if(width>=72) require(all.find("folder69")!=std::string::npos && all.find("world/item.py")!=std::string::npos,"folders/current file missing");
        }
        auto final=render_dashboard(stats,indicators,100,false,false,true);
        const auto contains = [](const auto& rows, std::string_view text) {
            return std::ranges::any_of(rows, [&](const auto& row) { return row.find(text) != std::string::npos; });
        };
        require(contains(final, "nxscriptpp " NXSCRIPTPP_VERSION) && contains(final, "pycdc 0  uncompyle6 0") &&
                contains(final, "Fast 0  Medium 0  Smart 0"), "missing title or decompilation totals");
        std::size_t originals=0;for(const auto& line:final) if(line.find("Original:")!=std::string::npos) ++originals;
        require(originals==stats.get_errors().size(),"final report dropped errors");
        RunStatistics empty;empty.start();empty.finish();
        auto lines=render_dashboard(empty,{},100,false,false,true);
        bool message=false;for(const auto& line:lines) message|=line.find("No input files qualify")!=std::string::npos;
        require(message,"empty selection message missing");

        // Render timing samples at a maximum of once per second; underlying
        // counters continue changing between samples.
        RunStatistics timed(10);timed.set_worker_count(1);timed.start(now);
        DisplayTimings display;display.sample(timed,now);
        timed.begin_job(0,0,"one.pyc","one.py",now);
        timed.complete(0,"one.pyc",{0,{},0,"one.py"},now+100ms);
        display.sample(timed,now+500ms);
        require(!display.average_ms,"average updated between one-second samples");
        display.sample(timed,now+1s);
        require(display.average_ms==100.0 && display.worker_average_ms[0]==100.0,"timing sample missing");
        timed.begin_job(0,1,"two.pyc","two.py",now+1s);
        timed.complete(0,"two.pyc",{1,{},0,"two.py"},now+1300ms);
        display.sample(timed,now+1500ms);
        require(display.average_ms==100.0 && timed.get_counts().completed==2,"timing cache freezes counts or flickers");
        display.sample(timed,now+2s);
        require(display.average_ms==200.0 && display.worker_average_ms[0]==200.0,"one-second sample didn't refresh");
        RunStatistics eta_stats(20);eta_stats.set_worker_count(1);eta_stats.start(now);
        for(std::uint64_t i=0;i<5;++i) {
            eta_stats.begin_job(0,i,"input.pyc","output.py",now+std::chrono::seconds(i));
            eta_stats.complete(0,"input.pyc",{i,{},0,"output.py"},now+std::chrono::seconds(i+1));
        }
        DisplayTimings eta_display;eta_display.sample(eta_stats,now+5s);
        require(eta_display.eta==15s,"initial displayed ETA wrong");
        eta_stats.begin_job(0,5,"input.pyc","output.py",now+5s);
        eta_stats.complete(0,"input.pyc",{5,{},0,"output.py"},now+5200ms);
        eta_display.sample(eta_stats,now+5200ms);
        require(eta_display.eta==15s,"ETA flickers between one-second samples");
        eta_display.sample(eta_stats,now+6s);
        require(eta_display.eta==14s,"ETA didn't refresh after a second");
        eta_stats.finish(now+6100ms);eta_display.sample(eta_stats,now+6100ms,true);
        require(eta_display.eta==0s,"final timing sample wasn't forced");

        // Two independent folder tables on a normal terminal; live output is
        // bounded by viewport height while the final report retains every row.
        auto wide=render_dashboard(stats,indicators,120,true,false,true);
        std::size_t repeated_headers=0;
        for(const auto& line:wide) if(line.find("Folder")!=std::string::npos && line.find("Folder",line.find("Folder")+1)!=std::string::npos) ++repeated_headers;
        require(repeated_headers==1,"folder list isn't displayed in two columns");
        auto tall=render_dashboard(stats,indicators,120,true,false,false,nullptr,100);
        std::size_t visible_errors=0;
        for(const auto& line:tall) if(line.find("Original:")!=std::string::npos) ++visible_errors;
        require(visible_errors>1,"remaining viewport doesn't show multiple errors");
        auto live=render_dashboard(stats,indicators,100,true,false,false,nullptr,23);
        require(live.size()<=23,"live frame exceeds viewport");
        RunStatistics many(64);
        many.set_worker_count(32);
        many.begin_job(31, 31, "client/hash31.enc", "client/destination31.py", now);
        auto read = render_dashboard(many, {}, 120, true, false, false, nullptr, 47);
        require(read.size() == 47 && contains(read, "client/hash31.enc") &&
                !contains(read, "workers in final report"), "last worker is hidden despite sufficient rows");
        many.update_progress(31, ProcessingStage::pycdc, "client/destination31.py", "destination31.py");
        auto processing = render_dashboard(many, {}, 120, true, false, false, nullptr, 90);
        require(processing.size() < 90 && contains(processing, "destination31.py") &&
                !contains(processing, "client/destination31.py"), "processing path or natural frame height is wrong");
        many.update_progress(31, ProcessingStage::write, "client/destination31.py");
        auto write = render_dashboard(many, {}, 120, true, false, false, nullptr, 47);
        require(contains(write, "client/destination31.py"), "write path should be relative to output");
        std::cout<<"Worker indicator, terminal text and dashboard layout passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
