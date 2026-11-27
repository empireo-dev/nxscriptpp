#pragma once

#include "job_item.h"

#include <cstddef>
#include <vector>

namespace nxscriptpp {

// Heuristic that evaluates number of cores appropriate for the job list
std::size_t eval_core_count(const std::vector<JobItem>& jobs, std::size_t max_core_count);

} // namespace nxscriptpp
