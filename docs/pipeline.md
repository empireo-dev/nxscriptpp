# Script conversion pipeline

A NeoX `.nxs` entry contains Python 2.7 bytecode with NeoX opcodes. Recovering
source takes three steps. First remove the encryption, then restore the
standard Python opcodes, then decompile the bytecode. `unpack` runs all three
steps for scripts from a folder, from supplied `.npk` archives, or from the
known script archives in a game installation. The result uses the embedded
script paths regardless of archive name.

| To keep | Use | What you get |
| --- | --- | --- |
| Decrypted bytecode | `decrypt` | A `.pyc` with NeoX opcodes. The output tree uses the script paths recovered from the entries. |
| Standard Python 2.7 bytecode | `deobfuscate` on the decrypted tree | A `.pyc` with standard opcodes. The paths on disk and the folder information inside the bytecode are preserved. |
| Python source | `unpack` on encrypted entries, or `decompile` on standard bytecode | A `.py` file after recompiling the source and verifying it against the input bytecode. |

## Choosing a workflow

For reading or editing scripts, start with `unpack`. If you already have
standard Python 2.7 `.pyc` files, start with `decompile`. To inspect the original
instructions or isolate a problem to one stage, save the intermediate `.pyc`
files and run the stages individually.

`pack` takes Python source and creates encrypted entries. It compiles the
source with CPython 2.7.3, converts the opcodes to NeoX, and encrypts the bytecode.
Every entry goes directly into the output folder. The script path is stored
inside the encrypted bytecode, so the flat output can still be unpacked into a
tree.

If you need to preserve the folders that held the original encrypted entries,
work with the bytecode tree. `decrypt` remembers those folders in the `.pyc`
files so `encrypt` can recreate them. Converting to `.py` leaves you with the
recovered paths on disk, and packing that source treats those paths as the
script paths.

[Command syntax and output paths](../USAGE.md)
