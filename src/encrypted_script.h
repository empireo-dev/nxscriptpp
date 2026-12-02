#pragma once

#include <cstdint>
#include <format>
#include <string>

namespace nxscriptpp {

inline constexpr char encrypted_script_extension[] = ".nxs";

inline std::string encrypted_script_name(std::uint32_t id)
{
    return std::format("{:08x}{}", id, encrypted_script_extension);
}

} // namespace nxscriptpp
