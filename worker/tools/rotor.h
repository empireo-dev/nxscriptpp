#pragma once

#include "third_party/rotor/rotor_core.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace nxscriptpp {

class Rotor {
public:
    explicit Rotor(std::string_view key);
    void encrypt(std::span<std::uint8_t> data);
    void decrypt(std::span<std::uint8_t> data);

private:
    RotorState _state{};
};

} // namespace nxscriptpp
