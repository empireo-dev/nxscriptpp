#include "archive_pack.h"
#include "archive_input.h"
#include "../core_count.h"
#include "../encrypted_script.h"
#include "../master.h"
#include "../worker/worker.h"

#include <npk/archive_update.hpp>
#include <npk/paths.hpp>

#include <algorithm>
#include <chrono>
#include <format>
#include <iostream>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace nxscriptpp {
namespace {
namespace fs = std::filesystem;

class StagingDirectory {
public:
    StagingDirectory()
    {
        const auto root = fs::canonical(fs::temp_directory_path());
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 64; ++attempt) {
            auto path = root / std::format("nxscriptpp-pack-{}-{}", stamp, attempt);
            if (fs::create_directory(path)) {
                _path = std::move(path);
                return;
            }
        }
        throw std::runtime_error("cannot create a staging directory");
    }

    ~StagingDirectory()
    {
        std::error_code ignored;
        fs::remove_all(_path, ignored);
    }

    const fs::path& path() const noexcept { return _path; }

private:
    fs::path _path;
};

const npk::Entry* find_script_entry(const npk::Archive& archive, const fs::path& path,
                                    bool allow_suffix)
{
    for (auto first = path.begin(); first != path.end(); ++first) {
        fs::path tail;
        for (auto part = first; part != path.end(); ++part) tail /= *part;
        if (const auto* entry = archive.find(script_archive_id(tail))) return entry;
        if (!allow_suffix) break;
    }
    return nullptr;
}

std::vector<npk::Change> plan_replacements(Master& master, const fs::path& target,
                                           const fs::path& staging, const std::optional<fs::path>& wanted,
                                           bool allow_suffix)
{
    auto archive = npk::Archive::open(target);
    if (!archive) throw std::runtime_error(archive.error().message);

    std::vector<npk::Change> changes;
    std::unordered_set<std::uint32_t> selected;
    Worker worker;
    npk::Decoder decoder;
    for (const auto& job : master.get_jobs()) {
        const auto path = wanted.value_or(allow_suffix ? job.path.relative_path()
                                                      : job.path.lexically_relative(job.input_root));
        const auto* entry = find_script_entry(*archive, path, allow_suffix && !wanted);
        if (!entry)
            throw std::runtime_error(npk::to_utf8(path) + " has no matching script in " + npk::to_utf8(target));
        if (!selected.insert(entry->id).second)
            throw std::runtime_error("multiple inputs target the same archive entry: " + npk::to_utf8(path));
        if (entry->packed_size > max_archive_payload_size || entry->raw_size > max_archive_payload_size)
            throw std::runtime_error("archive entry exceeds 128 MiB: " + npk::to_utf8(path));

        // Recover the old path, including prefixes omitted by the script hash.
        auto content = decoder.read(*archive, *entry);
        if (!content)
            throw std::runtime_error(npk::to_utf8(path) + ": " + content.error().message);
        const auto raw = std::span(*content);
        const auto bytes = std::span(reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size());
        auto unpacked = worker.decrypt(Buffer(bytes.begin(), bytes.end()));
        if (unpacked.error)
            throw std::runtime_error(npk::to_utf8(path) + ": " + *unpacked.error);
        unpacked.path.replace_extension(".py");
        if (script_archive_id(unpacked.path) != entry->id)
            throw std::runtime_error("script path does not match the archive entry ID: " + npk::to_utf8(path));
        master.set_job_script_path(job.id, std::move(unpacked.path));

        const auto packed = staging / encrypted_script_name(entry->id);
        changes.push_back({entry->id, [packed] { return npk::InputFile::read_all(packed); }});
    }
    return changes;
}
} // namespace

int pack_into_archive(Options options, std::size_t max_workers, RunObserver* observer)
{
    const auto target = fs::canonical(options.output);
    const auto timestamp = fs::last_write_time(target);
    const auto size = fs::file_size(target);
    const bool allow_suffix = fs::is_regular_file(options.input);
    const auto wanted = std::exchange(options.script_path, std::nullopt);
    const StagingDirectory staging;
    options.output = staging.path();
    Master master(std::move(options), max_workers);
    const auto changes = plan_replacements(master, target, staging.path(), wanted, allow_suffix);
    if (changes.empty()) {
        std::cout << "No Python source files to pack.\n";
        return 0;
    }
    master.init_workers(eval_core_count(master.get_jobs(), max_workers));
    master.run(observer);
    if (std::ranges::any_of(master.get_results(), [](const auto& result) { return result.failure.has_value(); }))
        throw std::runtime_error("packing failed before updating " + npk::to_utf8(target));

    if (fs::last_write_time(target) != timestamp || fs::file_size(target) != size)
        throw std::runtime_error("archive changed while compiling scripts: " + npk::to_utf8(target));
    const auto replaced = npk::replace_entries(target, changes);
    if (!replaced) throw std::runtime_error(replaced.error().message);
    const auto unchanged = std::ranges::count(replaced->files, true, &npk::Replacement::unchanged);
    const auto changed = replaced->files.size() - unchanged;
    std::cout << "Replaced " << changed << (changed == 1 ? " script entry, " : " script entries, ")
              << unchanged << " unchanged in " << npk::to_utf8(target) << '\n';
    return 0;
}

} // namespace nxscriptpp
