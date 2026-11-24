#pragma once
#include "job.h"
#include "decompile_stage.h"
#include <cstdint>
namespace nxscriptpp {
class Worker;
void execute_job(Worker& worker, const WorkerJob& job, std::uint64_t id, const DecompileProgress& progress = {});
}
