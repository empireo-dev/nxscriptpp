#include "dashboard.h"
#include "text.h"
#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/table.hpp>
#include <ftxui/screen/screen.hpp>
#include <ftxui/screen/string.hpp>
#include <algorithm>
#include <cmath>
#include <csignal>
#include <iomanip>
#include <iostream>
#include <sstream>
namespace nxscriptpp::ui {
namespace ft = ftxui;
namespace {
std::string number(std::size_t n) { return std::to_string(n); }
std::string average(std::optional<double> value) {
    if (!value) return "--";
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << *value << " ms";
    return out.str();
}
std::string duration(std::chrono::seconds seconds) {
    const auto n = seconds.count();
    std::ostringstream out;
    if (n >= 3600) out << n / 3600 << "h ";
    if (n >= 60) out << (n / 60) % 60 << "m ";
    out << n % 60 << "s";
    return out.str();
}
std::string_view stage(ProcessingStage value) {
    switch (value) {
    case ProcessingStage::pycdc: return "pycdc";
    case ProcessingStage::uncompyle6: return "uncompyle6";
    case ProcessingStage::complete: return "unknown";
    case ProcessingStage::read: return "read";
    case ProcessingStage::decrypt: return "decrypt";
    case ProcessingStage::deobfuscate: return "deobfuscate";
    case ProcessingStage::compile: return "compile";
    case ProcessingStage::obfuscate: return "obfuscate";
    case ProcessingStage::encrypt: return "encrypt";
    case ProcessingStage::verify_pycdc: return "verify pycdc";
    case ProcessingStage::verify_uncompyle6: return "verify uncompyle6";
    case ProcessingStage::write: return "write";
    }
    return "unknown";
}
ft::Color heart_color(Color value) {
    switch (value) {
    case Color::dim: return ft::Color::GrayDark;
    case Color::dark_green: return ft::Color::Green;
    case Color::turquoise: return ft::Color::Cyan;
    case Color::green: return ft::Color::GreenLight;
    case Color::bright_green: return ft::Color::GreenLight;
    case Color::red: return ft::Color::Red;
    case Color::bright_red: return ft::Color::RedLight;
    }
    return ft::Color::Default;
}
ft::Element panel(std::string title, ft::Element content) {
    content = content | ft::color(ft::Color::GrayLight);
    if (title.empty()) return content | ft::borderRounded | ft::color(ft::Color::Cyan);
    return ft::window(ft::text(" " + title + " ") | ft::bold,
                      content, ft::ROUNDED) | ft::color(ft::Color::Cyan);
}
ft::Element cell(std::string value, std::size_t width, ft::Color color = ft::Color::Default,
                 bool right = false) {
    value = clean_text(value);
    if (right && columns(value) < width) value.insert(0, width - columns(value), ' ');
    return ft::text(" " + fit(value, width)) | ft::color(color);
}
ft::Element table(std::vector<std::vector<ft::Element>> rows) {
    ft::Table result(std::move(rows));
    result.SelectAll().SeparatorVertical(ft::LIGHT, ft::color(ft::Color::GrayDark));
    result.SelectRow(0).DecorateCells(ft::bold | ft::color(ft::Color::Cyan));
    result.SelectRow(0).BorderBottom(ft::LIGHT, ft::color(ft::Color::GrayDark));
    return result.Render();
}
struct FolderRow {
    std::string name;
    CompletionStatistics counts;
    bool unresolved = false;
};
ft::Element folder_table(const std::vector<FolderRow>& folders, std::size_t width) {
    const auto digits = [&](std::string_view title, auto field) {
        auto result = title.size();
        for (const auto& folder : folders) result = std::max(result, number(folder.counts.*field).size());
        return result;
    };
    const auto total = digits("Total", &CompletionStatistics::completed);
    const auto good = digits("Good", &CompletionStatistics::good);
    const auto failed = digits("Fail", &CompletionStatistics::failed);
    const auto skipped = digits("Skip", &CompletionStatistics::skipped);
    const auto numeric = total + good + failed + skipped + 9; // Padding and column separators.
    const auto name = std::clamp<std::size_t>(width > numeric ? width - numeric : 1, 1, 40);
    std::vector<std::vector<ft::Element>> rows{{cell("Folder", name), cell("Total", total),
        cell("Good", good), cell("Fail", failed), cell("Skip", skipped)}};
    for (const auto& folder : folders) {
        if (folder.name.empty()) {
            rows.push_back({cell("", name), cell("", total), cell("", good), cell("", failed), cell("", skipped)});
            continue;
        }
        rows.push_back({cell(folder.name, name, ft::Color::Cyan),
            cell(folder.unresolved ? "--" : number(folder.counts.completed), total, ft::Color::Default, true),
            cell(folder.unresolved ? "--" : number(folder.counts.good), good, ft::Color::GreenLight, true),
            cell(number(folder.counts.failed), failed, folder.counts.failed ? ft::Color::RedLight : ft::Color::GrayDark, true),
            cell(folder.unresolved ? "--" : number(folder.counts.skipped), skipped, ft::Color::Yellow, true)});
    }
    return table(std::move(rows));
}
std::vector<std::string> screen_lines(ft::Screen& screen, bool styled, bool unicode) {
    std::vector<std::string> lines;
    if (styled) {
        std::istringstream input(screen.ToString());
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(std::move(line));
        }
    } else {
        for (int y = 0; y < screen.dimy(); ++y) {
            std::string line;
            for (int x = 0; x < screen.dimx(); ++x) {
                const auto& character = screen.at(x, y);
                line += character.empty() ? " " : character;
                if (ft::string_width(character) == 2) ++x;
            }
            lines.push_back(std::move(line));
        }
    }
    if (!unicode) {
        for (auto& line : lines) for (const auto& [glyph, ascii] : std::vector<std::pair<std::string, std::string>>{
            {"╭", "+"}, {"╮", "+"}, {"╰", "+"}, {"╯", "+"}, {"┌", "+"}, {"┐", "+"},
            {"└", "+"}, {"┘", "+"}, {"├", "+"}, {"┤", "+"}, {"┬", "+"}, {"┴", "+"},
            {"┼", "+"}, {"─", "-"}, {"│", "|"}, {"…", "."},
            {"█", "#"}, {"▏", "."}, {"▎", "."}, {"▍", "."}, {"▌", "."}, {"▋", "."}, {"▊", "."}, {"▉", "."}}) {
            std::size_t at = 0;
            while ((at = line.find(glyph, at)) != std::string::npos) { line.replace(at, glyph.size(), ascii); at += ascii.size(); }
        }
    }
    return lines;
}
}

std::vector<std::string> render_dashboard(const RunStatistics& stats, const std::vector<HeartbeatUI>& hearts,
    std::size_t width, bool unicode, bool styled, bool final, const DisplayTimings* timings, std::size_t height) {
    width = std::clamp<std::size_t>(width, 3, 500);
    const auto content_width = width > 4 ? width - 4 : 1;
    const auto& counts = stats.get_counts();
    const auto avg = timings ? timings->average_ms : counts.get_average_ms();
    const auto eta = timings ? timings->eta : stats.get_eta();
    ft::Elements sections;
    sections.push_back(panel("", ft::hbox({ft::text(" nxscript++ ") | ft::bold | ft::color(ft::Color::CyanLight),
        ft::text("NeoX script tools") | ft::dim, ft::filler()})));
    ft::Elements totals;
    totals.push_back(ft::hbox({ft::text(" Completed ") | ft::dim,
        ft::text(number(counts.completed) + "/" + number(stats.get_total())) | ft::bold,
        ft::filler(), ft::text("Workers " + number(stats.get_workers().size()) + "  "),
        ft::text(final ? "Finished " : "Processing ") | ft::color(ft::Color::GreenLight)}));
    totals.push_back(ft::hbox({ft::text(" Good " + number(counts.good) + "  ") | ft::color(ft::Color::GreenLight),
        ft::text("Skipped " + number(counts.skipped) + "  ") | ft::color(ft::Color::Yellow),
        ft::text("Failed " + number(counts.failed) + "  ") | ft::color(counts.failed ? ft::Color(ft::Color::RedLight) : ft::Color(ft::Color::Default)),
        ft::text("Unverified " + number(counts.unverified)) | ft::dim}));
    std::ostringstream percent; percent << std::fixed << std::setprecision(1) << stats.get_progress() * 100 << "% ";
    totals.push_back(ft::hbox({ft::text(" "), ft::gauge(static_cast<float>(stats.get_progress())) | ft::color(ft::Color::Cyan) | ft::flex,
                              ft::text(" " + percent.str()) | ft::bold}));
    const auto elapsed = duration(std::chrono::duration_cast<std::chrono::seconds>(stats.get_elapsed()));
    totals.push_back(ft::text(fit(" Avg " + average(avg) + "    ETA " + (eta ? duration(*eta) : "--") +
        "    Elapsed " + elapsed + "    Restarts " + number(stats.get_restarts()), content_width)) | ft::dim);
    if (!stats.get_total()) totals.push_back(ft::paragraph("No input files qualify for this command.") | ft::color(ft::Color::Yellow));
    if (final && !stats.get_failures_by_stage().empty()) {
        std::string failures = "Failures by stage:";
        for (const auto& [value, count] : stats.get_failures_by_stage()) failures += " " + std::string(stage(value)) + " " + number(count) + ";";
        for (const auto& part : wrap(failures, content_width)) totals.push_back(ft::text(part) | ft::color(ft::Color::RedLight));
    }
    sections.push_back(panel("TOTAL", ft::vbox(std::move(totals))));

    const bool compact = width < 62;
    const bool show_stage = width >= 110;
    const auto worker_lines = compact ? 3 : 1;
    const auto available = height > 10 ? height - 10 : 6;
    const auto worker_limit = height ? std::max<std::size_t>(1, available / (3 * worker_lines)) : stats.get_workers().size();
    const auto shown_workers = std::min(stats.get_workers().size(), worker_limit);
    ft::Element workers;
    if (compact) {
        ft::Elements entries;
        for (std::size_t i = 0; i < shown_workers; ++i) {
            const auto& worker = stats.get_workers()[i];
            const auto file = worker.current_job ? path_text(worker.output_path.empty() ? worker.input_path : worker.output_path) : "[idle]";
            const auto value = timings && i < timings->worker_average_ms.size() ? timings->worker_average_ms[i] : worker.counts.get_average_ms();
            entries.push_back(ft::text(fit("CPU " + number(i) + "  " + file, content_width)) | ft::color(ft::Color::Cyan));
            entries.push_back(ft::text(fit("Count " + number(worker.counts.completed) + "  Avg " + average(value) + "  Failed " + number(worker.counts.failed), content_width)));
            entries.push_back(ft::text(fit(worker.current_job ? std::string(stage(worker.stage)) : "idle", content_width)) | ft::dim);
        }
        workers = ft::vbox(std::move(entries));
    } else {
        const auto file_width = width > (show_stage ? 57u : 40u) ? width - (show_stage ? 57 : 40) : 8;
        std::vector<ft::Element> header{cell("CPU", 3), cell("HB", 2), cell("CURRENT FILE", file_width)};
        if (show_stage) header.push_back(cell("STAGE", 15));
        header.insert(header.end(), {cell("COUNT", 6), cell("AVG", 10), cell("FAILED", 6)});
        std::vector<std::vector<ft::Element>> rows{std::move(header)};
        for (std::size_t i = 0; i < shown_workers; ++i) {
            const auto& worker = stats.get_workers()[i];
            auto glyph = i < hearts.size() ? hearts[i].symbol() : std::string_view("○");
            std::string heartbeat = unicode ? std::string(glyph) : glyph == "○" ? "o" : "*";
            const auto file = worker.current_job ? path_text(worker.output_path.empty() ? worker.input_path : worker.output_path) : "[idle]";
            std::vector<ft::Element> row{cell(number(i), 3), cell(heartbeat, 2, i < hearts.size() ? heart_color(hearts[i].color()) : ft::Color::GrayDark),
                cell(file, file_width, worker.current_job ? ft::Color(ft::Color::Default) : ft::Color(ft::Color::GrayDark))};
            if (show_stage) row.push_back(cell(worker.current_job ? std::string(stage(worker.stage)) : "idle", 15, ft::Color::GrayDark));
            const auto value = timings && i < timings->worker_average_ms.size() ? timings->worker_average_ms[i] : worker.counts.get_average_ms();
            row.insert(row.end(), {cell(number(worker.counts.completed), 6, ft::Color::Default, true), cell(average(value), 10, ft::Color::Default, true),
                cell(number(worker.counts.failed), 6, worker.counts.failed ? ft::Color::RedLight : ft::Color::GrayDark, true)});
            rows.push_back(std::move(row));
        }
        workers = table(std::move(rows));
    }
    if (shown_workers < stats.get_workers().size()) workers = ft::vbox({workers,
        ft::text(" +" + number(stats.get_workers().size() - shown_workers) + " workers in final report") | ft::dim});
    sections.push_back(panel("CORES", workers));

    std::vector<FolderRow> folders{{"[root]", stats.get_root()}};
    for (const auto& [name, count] : stats.get_folders()) folders.push_back({path_text(name), count});
    CompletionStatistics unresolved; unresolved.failed = stats.get_unresolved_failures();
    folders.push_back({"[unresolved]", unresolved, true});
    const auto worker_height = shown_workers * worker_lines + (compact ? 2 : 4) + (shown_workers < stats.get_workers().size());
    const bool live_errors = height >= 3 + 6 + worker_height + 6 + 5 && !stats.get_errors().empty();
    const auto used = 3 + 6 + worker_height + (live_errors ? 5 : 0);
    auto folder_limit = height ? std::max<std::size_t>(1, height > used + 4 ? height - used - 4 : 1) : folders.size();
    const auto folder_rows = width >= 78 ? (folders.size() + 1) / 2 : folders.size();
    if (folder_rows > folder_limit && folder_limit > 1) --folder_limit; // Leave room for the overflow note.
    std::size_t hidden_folders = 0;
    ft::Element folder_content;
    if (width >= 78) {
        const auto split = (folders.size() + 1) / 2;
        std::vector<FolderRow> left(folders.begin(), folders.begin() + split), right(folders.begin() + split, folders.end());
        if (left.size() > folder_limit) { hidden_folders += left.size() - folder_limit; left.resize(folder_limit); }
        if (right.size() > folder_limit) { hidden_folders += right.size() - folder_limit; const auto last = right.back(); right.resize(folder_limit); right.back() = last; }
        right.resize(left.size()); // Keep column separators aligned through the last row.
        const auto half = (width - 3) / 2;
        folder_content = ft::hbox({folder_table(left, half) | ft::size(ft::WIDTH, ft::EQUAL, static_cast<int>(half)),
            ft::separator() | ft::color(ft::Color::Cyan), folder_table(right, half)});
    } else {
        if (folders.size() > folder_limit) { hidden_folders = folders.size() - folder_limit; const auto last = folders.back(); folders.resize(folder_limit); folders.back() = last; }
        folder_content = folder_table(folders, width > 2 ? width - 2 : 1);
    }
    if (hidden_folders) folder_content = ft::vbox({folder_content,
        ft::text(" +" + number(hidden_folders) + " folders in final report; enlarge terminal to see more") | ft::dim});
    sections.push_back(panel("FOLDERS", folder_content));

    const auto& errors = stats.get_errors();
    if (final || live_errors) {
        ft::Elements entries;
        const auto detail = [&](std::string label, std::string value, ft::Color color = ft::Color::Default) {
            const auto safe = clean_text(final ? value : value.substr(0, 512));
            if (!final) entries.push_back(ft::text(fit(label + safe, content_width)) | ft::color(color));
            else for (const auto& part : wrap(label + safe, content_width)) entries.push_back(ft::text(part) | ft::color(color));
        };
        if (errors.empty()) entries.push_back(ft::text(" No failures.") | ft::dim);
        const auto folder_height = std::min(folder_rows, folder_limit) + 4 + (hidden_folders != 0);
        const auto occupied = 3 + 6 + worker_height + folder_height + 2;
        const auto error_slots = height > occupied ? (height - occupied + 1) / 4 : 1;
        const auto visible_errors = std::min(errors.size(), std::max<std::size_t>(1, error_slots));
        const auto first = final ? 0 : errors.size() - visible_errors;
        for (std::size_t i = first; i < errors.size(); ++i) {
            if (i != first) entries.push_back(ft::text(""));
            const auto& error = errors[i];
            detail(error.failure.stage == ipc::FailureStage::communication ? "Crash / IPC: " :
                error.failure.kind == FailureKind::unverified ? "Unverified: " : "Error: ", error.failure.message, ft::Color::RedLight);
            detail("Original: ", path_text(error.input_path));
            if (final) {
                if (!error.output_path.empty()) detail("Resolved: ", path_text(error.output_path));
                detail("Stage: ", std::string(stage(error.failure.processing_stage)));
                if (!error.artifact_path.empty()) detail("Artifact: ", path_text(error.artifact_path), ft::Color::Yellow);
            } else detail("Stage: ", std::string(stage(error.failure.processing_stage)));
        }
        sections.push_back(panel(final ? "ERRORS" : "RECENT ERRORS", ft::vbox(std::move(entries))));
    }
    auto document = ft::vbox(std::move(sections));
    auto screen = ft::Screen::Create(ft::Dimension::Fixed(static_cast<int>(width)),
        height ? ft::Dimension::Fixed(static_cast<int>(height)) : ft::Dimension::Fit(document, true));
    ft::Render(screen, document);
    return screen_lines(screen, styled, unicode);
}
void Dashboard::start(boost::asio::io_context& context,const RunStatistics& stats) noexcept {
    try {
        _last_heartbeat_tick = HeartbeatUI::Clock::now();
        _statistics=&stats;_hearts.reserve(stats.get_workers().size());_diagnostics.resize(stats.get_workers().size());
        const auto seed=static_cast<std::uint32_t>(HeartbeatUI::Clock::now().time_since_epoch().count());
        for(std::size_t i=0;i<stats.get_workers().size();++i) _hearts.emplace_back(seed+static_cast<std::uint32_t>(i)*0x9e3779b9U);
        if(_terminal.get_interactive() && stats.get_running()) {
            _timer = std::make_unique<boost::asio::steady_timer>(context);
            _signals = std::make_unique<boost::asio::signal_set>(context, SIGINT, SIGTERM);
            _signals->async_wait([this](const boost::system::error_code& error, int signal) {
                if (error || _stopped) return;
                _terminal.restore();
                std::signal(signal, SIG_DFL);
                std::raise(signal);
            });
            draw(false);schedule();
        }
    } catch(...) {stop();}
}
void Dashboard::completed(const RunStatistics&,std::optional<std::size_t> worker,bool failed) noexcept {
    if(worker && *worker<_hearts.size()) {
        auto& heart=_hearts[*worker];heart.start();
        if(failed) heart.skip_beat();
    }

}
void Dashboard::diagnostic(std::size_t worker,std::string_view text) noexcept {
    try {if(worker<_diagnostics.size()) {auto& tail=_diagnostics[worker];tail.append(text);if(tail.size()>8192) tail.erase(0,tail.size()-8192);}}
    catch(...) {}
}
void Dashboard::stop() noexcept {
    _stopped=true;
    if(_timer) {try {_timer->cancel();} catch(...) {}}
    if(_signals) {try {_signals->cancel();} catch(...) {}}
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
    const auto now = HeartbeatUI::Clock::now();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - _last_heartbeat_tick);
    _last_heartbeat_tick += elapsed;
    for(std::size_t i=0;i<_hearts.size();++i) {
        auto& heart=_hearts[i];
        if(final || !_statistics->get_workers()[i].current_job) heart.stop();
        else {heart.start();heart.advance_time(static_cast<HeartbeatUI::Time>(elapsed.count()));}
    }
    _timings.sample(*_statistics, RunStatistics::Clock::now(), final);
    const auto size = _terminal.get_size();
    const auto width = final && !_terminal.get_interactive() ? 110 : size.width - 1;
    auto lines = render_dashboard(*_statistics, _hearts, width, _terminal.get_unicode(),
        _terminal.get_color(), final, &_timings, final ? 0 : size.height - 1);
    if(final) for(std::size_t i=0;i<_diagnostics.size();++i) if(!_diagnostics[i].empty()) {
        lines.push_back(fit("Worker "+number(i)+" diagnostics (last 8 KiB)",width,_terminal.get_unicode()));
        for(const auto& line:wrap(_diagnostics[i],width)) lines.push_back(line);
    }
    _terminal.present(lines,final,size);
}
void Dashboard::finish(const RunStatistics& stats) noexcept {
    stop();_statistics=&stats;
    try {draw(true);} catch(...) {std::cerr<<"nxscriptpp: could not render final report\n";}
}
}
