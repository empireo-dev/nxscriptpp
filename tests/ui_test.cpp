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
        std::cout<<"Heartbeat timing, terminal text and dashboard layout passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
