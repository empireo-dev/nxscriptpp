#include "archive_input.h"
#include "../encrypted_script.h"

#include <npk/install.hpp>
#include <npk/mounts.hpp>
#include <npk/paths.hpp>
#include <npk/read_range.hpp>

#include <algorithm>
#include <stdexcept>
#include <unordered_set>

namespace nxscriptpp {
namespace {
namespace fs = std::filesystem;

constexpr std::size_t block_size = 32 * 1024 * 1024;
constexpr std::size_t max_gap = 512 * 1024;

std::size_t priority(const fs::path& path)
{
    const auto mounts = npk::mounts();
    const auto parts = npk::path_parts(path);
    for (std::size_t i = 0; i < mounts.size(); ++i) {
        if (mounts[i].tree != npk::Tree::script) continue;
        auto archive = npk::from_utf8(mounts[i].root);
        archive += ".npk";
        const auto suffix = npk::path_parts(archive);
        if (parts.size() >= suffix.size() &&
            std::equal(suffix.begin(), suffix.end(), parts.end() - suffix.size(), npk::iequals_ascii))
            return i;
    }
    return mounts.size(); // Unrecognized names keep the supplied order.
}
} // namespace

bool is_npk(const fs::path& path)
{
    return npk::iequals_ascii(npk::to_utf8(path.extension()), ".npk");
}

std::vector<fs::path> find_script_archives(const fs::path& install)
{
    if (!npk::Installation::looks_like_one(install))
        throw std::runtime_error("not a recognized game installation: " + npk::to_utf8(install));

    std::vector<fs::path> paths;
    for (const auto& mount : npk::mounts()) {
        if (mount.tree != npk::Tree::script) continue;
        auto candidate = install / npk::from_utf8(mount.root);
        candidate += ".npk";
        if (fs::is_regular_file(candidate)) paths.push_back(std::move(candidate));
    }
    if (paths.empty())
        throw std::runtime_error("no known script archives found in " + npk::to_utf8(install));
    return paths;
}

ArchiveInput::ArchiveInput(std::vector<fs::path> paths)
{
    std::ranges::stable_sort(paths, {}, priority);
    std::unordered_set<std::uint32_t> claimed;
    for (auto& path : paths) {
        auto archive = npk::Archive::open(fs::absolute(path));
        if (!archive) throw std::runtime_error(archive.error().message);

        std::vector<npk::Entry> selected;
        for (const auto& entry : archive->entries())
            if (claimed.insert(entry.id).second) selected.push_back(entry);
        if (selected.empty()) continue;
        std::ranges::stable_sort(selected, {}, &npk::Entry::offset);

        const auto archive_index = _archives.size();
        _archives.push_back(std::move(*archive));
        const auto entry_at = [&](std::size_t index) -> const npk::Entry& { return selected[index]; };
        const auto valid = [&](const npk::Entry& entry) {
            return entry.packed_size <= max_archive_payload_size &&
                   entry.raw_size <= max_archive_payload_size &&
                   npk::stored_end(entry) <= _archives.back().file_size();
        };
        std::size_t valid_end = 0;
        for (std::size_t first = 0; first < selected.size();) {
            // Keep invalid entries in the job list for individual error reporting.
            auto last = first + 1;
            auto offset = std::uint64_t{selected[first].offset};
            std::uint64_t length = 0;
            if (valid(selected[first])) {
                if (first >= valid_end)
                    valid_end = std::find_if_not(selected.begin() + last, selected.end(), valid) - selected.begin();
                const auto range = npk::next_read_range(first, valid_end, entry_at, block_size, max_gap);
                offset = range.offset;
                length = range.size;
                last = range.next;
            }
            const auto range_index = _ranges.size();
            _ranges.push_back({archive_index, offset, static_cast<std::size_t>(length)});
            for (; first < last; ++first) _entries.push_back({selected[first], range_index});
        }
    }
}

fs::path ArchiveInput::label(std::size_t index) const
{
    const auto& job = _entries.at(index);
    return _archives[_ranges[job.range].archive].path() / encrypted_script_name(job.entry.id);
}

std::vector<std::uint8_t> ArchiveInput::read(std::size_t index)
{
    const auto& job = _entries.at(index);
    const auto& range = _ranges[job.range];
    const auto& archive = _archives[range.archive];
    if (job.entry.raw_size > max_archive_payload_size ||
        job.entry.packed_size > max_archive_payload_size)
        throw std::runtime_error("archive entry exceeds 128 MiB");
    if (npk::stored_end(job.entry) > archive.file_size())
        throw std::runtime_error("archive entry runs past the end of the file");

    if (_current_range != job.range) {
        _current_range.reset();
        _block.resize(range.size);
        if (auto result = archive.file().read_at(range.offset, _block); !result)
            throw std::runtime_error(result.error().message);
        _current_range = job.range;
    }
    const auto stored = std::span(_block).subspan(job.entry.offset - range.offset, job.entry.packed_size);
    // The decoder mutates its input. Keep the bulk buffer reusable.
    std::vector<std::byte> copy(stored.begin(), stored.end());
    std::vector<std::uint8_t> payload(job.entry.raw_size);
    if (auto result = _decoder.decode(copy, job.entry, std::as_writable_bytes(std::span(payload))); !result)
        throw std::runtime_error(result.error().message);
    return payload;
}

} // namespace nxscriptpp
