#pragma once

#include <cstdint>
#include <filesystem>

namespace nxscriptpp {

struct JobItem {
    std::uint64_t id;
    std::filesystem::path path;
};

} // namespace nxscriptpp
