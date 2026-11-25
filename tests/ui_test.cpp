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
        HeartbeatUI::Clock::time_point now{};
        HeartbeatUI h(42,[&]{return now;});
        const auto before=h.symbol();const auto color=h.color();
        h.calibrate_time(100);require(h.symbol()==before && h.color()==color,"calibration changed phase");
        h.skip_beat();require(h.symbol()==before,"skip didn't preserve initial size");
        now+=100ms;require(h.symbol()=="·" && h.color()==Color::red,"missing small red beat");
        h.skip_beat();now+=100ms;require(h.symbol()=="⬤" && h.color()==Color::bright_red,"skip restarted active overlay");
        now+=300ms;require(h.symbol()=="⬤" && h.color()==Color::bright_green,"lazy recovery missing");
        h.advance_time(0);require(h.symbol()=="⬤","recovery didn't position regular phase");
        h.stop();h.advance_time(100);require(h.symbol()=="○" && h.color()==Color::dim,"stopped heartbeat animates");
        h.start();require(h.symbol()=="⬤","start lost stored phase");
        h.calibrate_time(1);h.advance_time(1000000);require(!h.symbol().empty(),"small-cycle overflow");
        HeartbeatUI slow(42), period(42);
        slow.advance_time(150);
        require(slow.symbol()==period.symbol(),"regular heartbeat isn't a 150-frame (7.5 second) cycle");
        HeartbeatUI old_speed(42), new_speed(42);old_speed.calibrate_time(30);
        for(unsigned i=0;i<40;++i) {
            require(old_speed.symbol()==new_speed.symbol() && old_speed.color()==new_speed.color(),"heartbeat speed isn't exactly five times slower");
            old_speed.advance_time();new_speed.advance_time(5);
        }
        HeartbeatUI other(111);require(other.symbol()!=HeartbeatUI(42).symbol() || other.color()!=HeartbeatUI(42).color(),"initial phases synchronize");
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
        std::vector<HeartbeatUI> hearts;hearts.emplace_back(1);hearts.emplace_back(2);
        for(auto width:{3u,18u,40u,55u,72u,100u,180u}) {
            const auto lines=render_dashboard(stats,hearts,width,true,false,true);
            std::string all;
            for(const auto& line:lines) {require(columns(line)<=width,"layout overflow");require(line.find('\x1b')==std::string::npos,"untrusted escape reached frame");all+=line;}
            if(width>=72) require(all.find("folder69")!=std::string::npos && all.find("world/item.py")!=std::string::npos,"folders/current file missing");
        }
        auto final=render_dashboard(stats,hearts,100,false,false,true);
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
        auto wide=render_dashboard(stats,hearts,120,true,false,true);
        std::size_t repeated_headers=0;
        for(const auto& line:wide) if(line.find("Folder")!=std::string::npos && line.find("Folder",line.find("Folder")+1)!=std::string::npos) ++repeated_headers;
        require(repeated_headers==1,"folder list isn't displayed in two columns");
        auto live=render_dashboard(stats,hearts,100,true,false,false,nullptr,23);
        require(live.size()==23,"live frame exceeds viewport");
        std::cout<<"Heartbeat timing, terminal text and dashboard layout passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
