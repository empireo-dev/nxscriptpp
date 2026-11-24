#pragma once

#include <cstdint>
#include <filesystem>

namespace nxscriptpp {

struct JobItem {
    std::uint64_t id;
    std::filesystem::path path;
    bool force_uncompyle6 = false;
};

} // namespace nxscriptpp
