#pragma once

#include <string>

struct _object;

namespace nxscriptpp {

// These are comparison-model outcomes, not proofs about arbitrary program behavior.
enum class VerificationStatus { same, different, inconclusive };
enum class VerificationStage { exact, normalized, control_flow };

struct VerificationResult {
    VerificationStatus status;
    VerificationStage stage;
    const char* reason;

    // Both different and inconclusive must take the conservative failure path.
    explicit operator bool() const noexcept { return status == VerificationStatus::same; }
};

struct VerificationMiss {
    int first_line = 0;
    unsigned depth = 0;
    std::string scope;
};

// Borrowed Python 2.7 code objects; requires the worker's initialized interpreter.
// Malformed bytecode and Python API errors throw. No inspected code is executed.
VerificationResult verify_code_objects(_object* original, _object* rebuilt, VerificationMiss* miss = nullptr);

} // namespace nxscriptpp
