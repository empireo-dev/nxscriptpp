#pragma once

#include <npk/archive.hpp>
#include <npk/decoder.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace nxscriptpp {

inline constexpr std::uint32_t max_archive_payload_size = 128 * 1024 * 1024;

bool is_npk(const std::filesystem::path& path);
std::vector<std::filesystem::path> find_script_archives(const std::filesystem::path& install);

class ArchiveInput {
public:
    explicit ArchiveInput(std::vector<std::filesystem::path> paths);

    std::size_t size() const noexcept { return _entries.size(); }
    std::filesystem::path label(std::size_t index) const;

    // Called by a single reader. Jobs are submitted in storage order.
    std::vector<std::uint8_t> read(std::size_t index);

private:
    struct EntryJob {
        npk::Entry entry;
        std::size_t range;
    };
    struct Range {
        std::size_t archive;
        std::uint64_t offset;
        std::size_t size;
    };

    std::vector<npk::Archive> _archives;
    std::vector<EntryJob> _entries;
    std::vector<Range> _ranges;
    npk::Decoder _decoder;
    std::vector<std::byte> _block;
    std::optional<std::size_t> _current_range;
};

} // namespace nxscriptpp
