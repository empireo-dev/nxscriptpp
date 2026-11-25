#include "dashboard.h"
#include "text.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
namespace nxscriptpp::ui {
namespace {
std::string number(std::size_t n) {return std::to_string(n);}
std::string average(const CompletionStatistics& c) {
    if(!c.get_average_ms()) return "--";
    std::ostringstream out;out<<std::fixed<<std::setprecision(1)<<*c.get_average_ms()<<"ms";return out.str();
}
std::string duration(std::chrono::seconds seconds) {
    const auto n=seconds.count();
    std::ostringstream s;
    if(n>=3600) s<<n/3600<<"h ";
    if(n>=60) s<<(n/60)%60<<"m ";
    s<<n%60<<"s";return s.str();
}
std::string_view stage(ProcessingStage s) {
    switch(s) {
    case ProcessingStage::pycdc:return "pycdc";
    case ProcessingStage::uncompyle6:return "uncompyle6 + verify";
    case ProcessingStage::complete:return "unknown";
    case ProcessingStage::read:return "read";
    case ProcessingStage::decrypt:return "decrypt";
    case ProcessingStage::deobfuscate:return "deobfuscate";
    case ProcessingStage::compile:return "compile";
    case ProcessingStage::obfuscate:return "obfuscate";
    case ProcessingStage::encrypt:return "encrypt";
    case ProcessingStage::verify_pycdc:return "verify pycdc";
    case ProcessingStage::verify_uncompyle6:return "verify uncompyle6";
    case ProcessingStage::write:return "write";
    }
    return "unknown";
}
std::string_view ansi(Color color) {
    switch(color) {
    case Color::dim:return "\x1b[90m";
    case Color::dark_green:return "\x1b[32m";
    case Color::turquoise:return "\x1b[36m";
    case Color::green:return "\x1b[92m";
    case Color::bright_green:return "\x1b[1;92m";
    case Color::red:return "\x1b[31m";
    case Color::bright_red:return "\x1b[1;91m";
    }
    return "";
}
}
std::vector<std::string> render_dashboard(const RunStatistics& s,const std::vector<HeartbeatUI>& hearts,
    std::size_t width,bool unicode,bool color,bool final) {
    width=std::max<std::size_t>(3,width);
    std::vector<std::string> lines;
    const auto add=[&](std::string_view line) {lines.push_back(fit(line,width,unicode));};
    const auto paragraph=[&](std::string_view line) {for(const auto& part:wrap(line,width)) add(part);};
    const auto detail=[&](std::string_view label,std::string_view value) {
        auto safe=clean_text(final?value:value.substr(0,1024));
        if(!final && columns(safe)>240) safe=fit(safe,240,unicode);
        const auto parts=wrap(std::string(label)+safe,width);
        for(const auto& part:parts) add(part);
    };
    add("N X S C R I P T ++");add(std::string(std::min<std::size_t>(width,60),'='));
    paragraph("TOTAL   Workers: "+number(s.get_workers().size())+(final?"   Finished":"   Processing"));
    const auto& c=s.get_counts();
    paragraph("Completed: "+number(c.completed)+"/"+number(s.get_total())+"   Avg: "+average(c));
    paragraph("Good: "+number(c.good)+"   Skipped: "+number(c.skipped)+"   Failed: "+number(c.failed)+"   Unverified: "+number(c.unverified));
    const auto bar=width>14?std::min<std::size_t>(50,width-14):1;
    const auto filled=static_cast<std::size_t>(s.get_progress()*bar);
    std::ostringstream percent;percent<<std::fixed<<std::setprecision(1)<<s.get_progress()*100;
    if(width<18) paragraph("Progress: "+percent.str()+"%");
    else add("["+std::string(filled,'#')+std::string(bar-filled,'.')+"] "+percent.str()+"%");
    auto eta=s.get_eta();
    paragraph("Elapsed: "+duration(std::chrono::duration_cast<std::chrono::seconds>(s.get_elapsed()))+
        "   ETA: "+(eta?duration(*eta):"--")+"   Restarts: "+number(s.get_restarts()));
    if(s.get_total()==0) paragraph("No input files qualify for this command.");
    if(!s.get_failures_by_stage().empty()) {
        std::string failures="Failures by stage:";
        for(const auto& [value,count]:s.get_failures_by_stage()) failures+=" "+std::string(stage(value))+" "+number(count)+";";
        for(const auto& part:wrap(failures,width)) add(part);
    }
    add("");add("CORES");
    const bool compact=width<72;
    if(!compact) add("CPU  HB  "+fit("CURRENT FILE",width-44,unicode)+" "+fit("COUNT",7)+" "+fit("AVG",10)+" FAILED");
    for(std::size_t i=0;i<s.get_workers().size();++i) {
        const auto& w=s.get_workers()[i];
        auto symbol=i<hearts.size()?hearts[i].symbol():std::string_view("○");
        std::string hb=unicode?std::string(symbol):symbol=="○"?"o":"*";
        if(color && i<hearts.size()) hb=std::string(ansi(hearts[i].color()))+hb+"\x1b[0m";
        const auto file=w.current_job?path_text(w.output_path.empty()?w.input_path:w.output_path):"[idle]";
        if(compact) {
            lines.push_back(fit("CPU "+number(i),std::min<std::size_t>(10,width-2),unicode)+" "+hb);
            add("  "+file);
            paragraph("  Count: "+number(w.counts.completed)+"  Avg: "+average(w.counts)+"  Failed: "+number(w.counts.failed));
        } else {
            lines.push_back(fit(number(i),5)+hb+"   "+fit(file,width-44,unicode)+" "+
                fit(number(w.counts.completed),7)+" "+fit(average(w.counts),10)+" "+fit(number(w.counts.failed),6));
        }
        paragraph(w.current_job?"  Stage: "+std::string(stage(w.stage)):"  Stage: idle");
    }
    add("");add("FOLDERS");
    std::size_t folder_width=20;
    for(const auto& [name,count]:s.get_folders()) folder_width=std::max(folder_width,columns(path_text(name)));
    folder_width=std::min<std::size_t>({folder_width,40,width>32?width-32:width});
    const auto row=[&](std::string_view name,const CompletionStatistics& count,bool unresolved=false) {
        if(width<55) { add(name);paragraph("  Total: "+(unresolved?std::string("--"):number(count.completed))+"  Good: "+(unresolved?std::string("--"):number(count.good)));paragraph("  Failed: "+number(count.failed)+"  Skipped: "+number(count.skipped)); }
        else add(fit(name,folder_width,unicode)+" "+fit(unresolved?"--":number(count.completed),7)+" "+fit(unresolved?"--":number(count.good),7)+" "+fit(number(count.failed),7)+" "+fit(number(count.skipped),7));
    };
    if(width>=55) add(fit("Folder",folder_width)+" "+fit("Total",7)+" "+fit("Good",7)+" "+fit("Failed",7)+" Skipped");
    row("[root]",s.get_root());
    for(const auto& [name,count]:s.get_folders()) row(path_text(name),count);
    CompletionStatistics unresolved;unresolved.failed=s.get_unresolved_failures();row("[unresolved]",unresolved,true);
    add("");add(final?"ERRORS":"RECENT ERRORS");
    const auto& errors=s.get_errors();
    if(errors.empty()) add("None.");
    const auto first=final || errors.size()<3?0:errors.size()-3;
    if(first) add("Showing last 3 of "+number(errors.size())+"; all errors will appear in the final report.");
    for(std::size_t i=first;i<errors.size();++i) {
        const auto& e=errors[i];
        detail(e.failure.stage==ipc::FailureStage::communication?"Worker crash / IPC: ":
               e.failure.kind==FailureKind::unverified?"Unverified: ":"Error: ",e.failure.message);
        detail("  Original: ",path_text(e.input_path));
        if(!e.output_path.empty()) detail("  Resolved: ",path_text(e.output_path));
        detail("  Stage: ",stage(e.failure.processing_stage));
        if(!e.artifact_path.empty()) detail("  Artifact: ",path_text(e.artifact_path));
        add("");
    }
    return lines;
}
void Dashboard::start(boost::asio::io_context& context,const RunStatistics& stats) noexcept {
    try {
        _statistics=&stats;_hearts.reserve(stats.get_workers().size());_diagnostics.resize(stats.get_workers().size());
        const auto seed=static_cast<std::uint32_t>(HeartbeatUI::Clock::now().time_since_epoch().count());
        for(std::size_t i=0;i<stats.get_workers().size();++i) _hearts.emplace_back(seed+static_cast<std::uint32_t>(i)*0x9e3779b9U);
        if(_terminal.get_interactive() && stats.get_running()) {
            _timer=std::make_unique<boost::asio::steady_timer>(context);draw(false);schedule();
        }
    } catch(...) {stop();}
}
void Dashboard::completed(const RunStatistics& stats,std::optional<std::size_t> worker,bool failed) noexcept {
    if(worker && *worker<_hearts.size()) {
        auto& heart=_hearts[*worker];heart.start();
        if(_calibrated) heart.advance_time();
        if(failed) heart.skip_beat();
    }
    if(!_calibrated && stats.get_counts().completed>=64 && !stats.get_workers().empty()) {
        const auto elapsed=std::chrono::duration<double>(stats.get_elapsed()).count();
        const auto average=elapsed*stats.get_workers().size()/stats.get_counts().completed;
        const auto cycle=static_cast<HeartbeatUI::Time>(std::clamp(average>0?std::round(1.5/average):4096.0,1.0,4096.0));
        for(auto& heart:_hearts) heart.calibrate_time(cycle);
        _calibrated=true;
    }
}
void Dashboard::diagnostic(std::size_t worker,std::string_view text) noexcept {
    try {if(worker<_diagnostics.size()) {auto& tail=_diagnostics[worker];tail.append(text);if(tail.size()>8192) tail.erase(0,tail.size()-8192);}}
    catch(...) {}
}
void Dashboard::stop() noexcept {
    _stopped=true;
    if(_timer) {try {_timer->cancel();} catch(...) {}}
}
void Dashboard::schedule() {
    if(_stopped || !_timer) return;
    _timer->expires_after(std::chrono::milliseconds{50});
    _timer->async_wait([this](const boost::system::error_code& error) {
        if(error || _stopped) return;
        try {draw(false);schedule();} catch(...) {stop();}
    });
}
void Dashboard::draw(bool final) {
    for(std::size_t i=0;i<_hearts.size();++i) {
        auto& heart=_hearts[i];
        if(final || !_statistics->get_workers()[i].current_job) heart.stop();
        else {heart.start();heart.advance_time(_calibrated?0:1);}
    }
    const auto width=final && !_terminal.get_interactive()?100:_terminal.get_size().width-1;
    auto lines=render_dashboard(*_statistics,_hearts,width,_terminal.get_unicode(),_terminal.get_color(),final);
    if(final) for(std::size_t i=0;i<_diagnostics.size();++i) if(!_diagnostics[i].empty()) {
        lines.push_back(fit("Worker "+number(i)+" diagnostics (last 8 KiB)",width,_terminal.get_unicode()));
        for(const auto& line:wrap(_diagnostics[i],width)) lines.push_back(line);
    }
    _terminal.present(lines,final);
}
void Dashboard::finish(const RunStatistics& stats) noexcept {
    stop();_statistics=&stats;
    try {draw(true);} catch(...) {std::cerr<<"nxscriptpp: could not render final report\n";}
}
}
