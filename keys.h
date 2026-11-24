#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace nxscriptpp::keys {
inline constexpr std::string_view rotor_key = "j2h56ogodh3sej2h56ogodh3sej2h56ogodh3sej2h56ogodh3se=dziaq.j2h56ogodh3se|os=5v7!\"-234=dziaq.j2h56ogodh3se|os=5v7!\"-234=dziaq.j2h56ogodh3se|os=5v7!\"-234=dziaq.j2h56ogodh3se|os=5v7!\"-234=dziaq.j2h56ogodh3se|os=5v7!\"-234!#=dziaq.=dziaq.=dziaq.=dziaq.=dziaq.=dziaq.=dziaq.|os=5v7!\"-234|os=5v7!\"-234*&'";
// Encrypted zlib-header prefixes documented in nxdocs/packaging/scripts/encryption.md.
inline constexpr std::array<std::array<std::uint8_t, 2>, 2> wrapped_markers{{
    {0x1d, 0x04}, {0x15, 0x23}
}};
inline constexpr std::uint8_t xor_mask = 0x9a;
inline constexpr std::size_t mask_length = 128;
inline constexpr std::uint32_t archive_hash_seed = 0x9747b28c;
} // namespace nxscriptpp::keys
