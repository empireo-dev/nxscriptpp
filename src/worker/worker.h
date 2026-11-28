#pragma once

#include "decompile_stage.h"
#include "decompilation.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <memory>

namespace nxscriptpp {

class Pycdc;
class PythonTools;
class Rotor;

using Buffer = std::vector<std::uint8_t>;

// Hash the archive-relative Python source path as a NeoX script entry ID.
std::uint32_t script_archive_id(std::filesystem::path path);

enum class ArtifactKind { none, intermediate, unverified_source };

struct WorkerResult {
    Buffer data;
    std::filesystem::path path; // Relative to the output root, never an absolute path.
    std::optional<std::string> error;
    ProcessingStage stage = ProcessingStage::complete;
    FailureKind failure_kind = FailureKind::failed;
    ArtifactKind artifact = ArtifactKind::none;
    std::optional<Decompilation> decompilation;
};

class Worker {
public:
    Worker();
    ~Worker();

    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    WorkerResult decrypt(Buffer data, const std::filesystem::path& encrypted_folder = {});
    WorkerResult encrypt(Buffer data, const std::filesystem::path& relative_path,
                         const std::optional<std::filesystem::path>& script_path = {});
    WorkerResult deobfuscate(Buffer data);
    WorkerResult obfuscate(Buffer data);
    WorkerResult decompile(Buffer data, bool force_uncompyle6 = false,
                           const DecompileProgress& progress = {});
    WorkerResult compile(Buffer data, const std::filesystem::path& script_path);
    WorkerResult unpack(Buffer data, const std::filesystem::path& encrypted_folder = {},
                        bool force_uncompyle6 = false, const DecompileProgress& progress = {},
                        std::optional<ProcessingStage> stop_before = {});
    WorkerResult pack(Buffer data, const std::filesystem::path& relative_path,
                      const std::optional<std::filesystem::path>& script_path = {},
                      const DecompileProgress& progress = {},
                      std::optional<ProcessingStage> stop_before = {});

    bool get_python_loaded() const noexcept;
    bool get_pycdc_loaded() const noexcept;
    bool get_rotor_loaded() const noexcept;

private:
    void init_python();
    void init_pycdc();
    void init_rotor();

    // Set only after successful initialization. Reusable resources will be
    // owned here when their tools are added; job data belongs to the caller.
    bool _python_loaded = false;
    std::unique_ptr<PythonTools> _python_tools;
    bool _pycdc_loaded = false;
    std::unique_ptr<Pycdc> _pycdc;
    bool _rotor_loaded = false;
    std::unique_ptr<Rotor> _rotor;
};

} // namespace nxscriptpp
