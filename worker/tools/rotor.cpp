#include "rotor.h"

namespace nxscriptpp {

Rotor::Rotor(std::string_view key)
{
    rotor_init(&_state, reinterpret_cast<const unsigned char*>(key.data()), key.size());
}

void Rotor::encrypt(std::span<std::uint8_t> data)
{
    rotor_encrypt(&_state, data.data(), data.size());
}

void Rotor::decrypt(std::span<std::uint8_t> data)
{
    rotor_decrypt(&_state, data.data(), data.size());
}

} // namespace nxscriptpp
