#include "core_count.h"

#include <algorithm>

namespace nxscriptpp {

std::size_t eval_core_count(const std::vector<JobItem>& jobs, std::size_t max_core_count)
{
    if (jobs.empty())
        return 0;

    return std::min(max_core_count, 1 + jobs.size() / 128);
}

} // namespace nxscriptpp
