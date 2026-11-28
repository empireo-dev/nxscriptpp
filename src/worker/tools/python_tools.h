#pragma once
#include "verify.h"
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include <stdexcept>
#include <utility>
namespace nxscriptpp {
// A rendered candidate compiled successfully, but comparison rejected it.
class VerificationRejected : public std::runtime_error {
public:
    VerificationRejected(std::string message, std::vector<std::uint8_t> source)
        : std::runtime_error(std::move(message)), _source(std::move(source)) {}
    std::vector<std::uint8_t> take_source() { return std::move(_source); }
private:
    std::vector<std::uint8_t> _source;
};
class PythonTools {
public:
    PythonTools();
    ~PythonTools();
    std::vector<std::uint8_t> compile(std::span<const std::uint8_t> source, const std::string& filename);
    VerificationResult verify(std::span<const std::uint8_t> original, std::span<const std::uint8_t> source,
                              VerificationMiss* miss = nullptr);
    // Returns only a source candidate accepted by the native verifier.
    std::vector<std::uint8_t> decompile(std::span<const std::uint8_t> original,
                                       VerificationStage* accepted_stage = nullptr);
private:
    struct State;
    std::unique_ptr<State> _state;
};
}
