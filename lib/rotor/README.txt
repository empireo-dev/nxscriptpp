Historical CPython rotor implementation
======================================

Reference: CPython v2.3.7, Modules/rotormodule.c
https://github.com/python/cpython/blob/v2.3.7/Modules/rotormodule.c
Reference SHA256: f0d9d9a960d40a0a49dd2a57a4aa4306903553a702feda23de40aa7351c47077

rotormodule.c.reference is the unchanged upstream source. Its copyright and
permission notice is retained in LICENSE and in the adapted C source/header.
The reference's original comments and history are preserved in that file.

2026-11-24 -- nxscriptpp adaptation:
- Removed Python bindings, PyObject state and dynamic allocation.
- Fixed the engine to six rotors and a 256-byte alphabet, matching the default.
- Added explicit key lengths and portable 16-bit signed seed conversion.
- Retained the original RNG, permutation, encryption, decryption and byte-sized
  rotor advancement, including carry wraparound.
- Built the key-derived tables once and saved the initial positions. Each call
  resets positions rather than rebuilding tables.
- Used size_t buffer lengths and in-place transforms.

worker/tools/rotor.h provides the C++ interface. This engine has no dependency
on Python and no game-specific key; the worker selects its cipher parameter.
