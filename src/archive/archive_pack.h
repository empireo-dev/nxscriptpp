#pragma once

#include <cstddef>

namespace nxscriptpp {

struct Options;
class RunObserver;

int pack_into_archive(Options options, std::size_t max_workers, RunObserver* observer = nullptr);

} // namespace nxscriptpp
