#pragma once
#include "processing_stage.h"
#include <filesystem>
#include <functional>
namespace nxscriptpp {
using DecompileStage = ProcessingStage;
using DecompileProgress = std::function<void(ProcessingStage, const std::filesystem::path&)>;
}
