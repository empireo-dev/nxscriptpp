#pragma once
#include "job.h"
#include "ipc/result_wire.h"
#include "ipc/protocol.h"
#include "decompile_stage.h"
#include <cstdint>
namespace nxscriptpp {
class Worker;
ipc::ResultWire execute_job(Worker& worker, const WorkerJob& job, std::uint64_t id,
                           const DecompileProgress& progress = {},
                           std::optional<ipc::Buffer> archive_payload = {});
}
