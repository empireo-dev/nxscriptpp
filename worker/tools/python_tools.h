#pragma once
#include "verify.h"
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>
namespace nxscriptpp {
class PythonTools {
public:
    PythonTools();
    ~PythonTools();
    std::vector<std::uint8_t> compile(std::span<const std::uint8_t> source, const std::string& filename);
    VerificationResult verify(std::span<const std::uint8_t> original, std::span<const std::uint8_t> source);
    // Returns only a source candidate accepted by the native verifier.
    std::vector<std::uint8_t> decompile(std::span<const std::uint8_t> original);
private:
    struct State;
    std::unique_ptr<State> _state;
};
}
