#pragma once
#include <cstdint>
namespace nxscriptpp {
// The first three values preserve the existing decompiler progress tags.
enum class ProcessingStage : std::uint8_t {
    pycdc, uncompyle6, complete, read, decrypt, deobfuscate, compile,
    obfuscate, encrypt, verify_pycdc, verify_uncompyle6, write
};
enum class FailureKind : std::uint8_t { failed, unverified };
}
