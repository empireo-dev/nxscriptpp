# nxscriptpp

C++ rewrite of `nxscript`. It decodes and decompiles the Python 2.7 scripts
used by NetEase’s NeoX game engine. It can also compile and pack scripts back
into NeoX entries. It reads scripts directly from `.npk` archives and can
replace scripts inside an existing archive.

- Extracts and **correctly decompiles 100% of the scripts** in Harry Potter:
  Magic Awakened Global PC client build `2.2.22351.1202661`.
- **Verifies each decompilation** by recompiling the source with CPython 2.7.3
  and comparing it with the restored bytecode.
- Runs jobs in **parallel** across all logical CPU cores on large batches.
- A local run decompiled the full script set in about **four minutes** on an
  Intel Core i9-9900K.
- Uses **pycdcplus**, a heavily patched fork of the pycdc Python decompiler.
  [pycdcplus on GitHub](https://github.com/empireo-dev/pycdcplus)
- pycdcplus includes around 200 individual bug fixes compared with pycdc.
- Includes uncompyle6 as a fallback, with its own patches embedded in the
  executable.

## Quick start

Use `unpack` to recover verified `.py` files from a game installation, NeoX
script archives, or extracted `.enc` files.

```sh
# Find script archives in the game installation.
nxscriptpp unpack --install "path/to/Magic Awakened" --out recovered

# Recover an entire script tree.
nxscriptpp unpack --in unpacked/script --out recovered

# Stop after restoring standard Python 2.7 bytecode.
nxscriptpp decrypt --in unpacked/script --out neox-bytecode
nxscriptpp deobfuscate --in neox-bytecode --out python-bytecode

# Pack one Python 2.7 script with a specific archive-relative path.
nxscriptpp pack --in recovered/ui/item.py --path ui/item.py --out packed

# Replace that script in an existing archive.
nxscriptpp pack --in recovered/ui/item.py --path ui/item.py --out scripts.npk
```

The eight commands cover the full pipeline and its individual stages.
[Commands, options, and output paths](USAGE.md)

On Windows, put `nxscriptpp.exe` in the game folder. Double-click it to unpack
the installation’s script archives, or drop `.npk` files onto it.
[Windows mouse workflows](USAGE.md#windows-mouse-workflows)

## Verification

`nxscriptpp `uses two decompilers, `pycdcplus `and `uncompyle6`. Both can and often do produce incorrect Python source. Both have been patched for nxscriptpp, with the most extensive changes in pycdcplus.

Pycdcplus first decompiles the original Python 2.7 bytecode into source text.
nxscriptpp compiles that text back with CPython 2.7.3 to produce a second set of
bytecode. It compares the recompiled bytecode with the original to check that
the decompiled source preserves the script’s logic. The verifier tries three
tiers in order and stops at the first match:

1. **Quick** compares the instruction sequence, operands, and jump targets.
2. **Medium** ignores supported local differences, such as no-op instructions
   and jumps to the next instruction, while preserving instruction order.
3. **Smart** compares reachable operations and control flow across different
   bytecode layouts.

If the pycdcplus attempt fails, uncompyle6 decompiles the original bytecode into
its own source text. nxscriptpp compiles that text and compares the result
against the same original bytecode, again using Quick, Medium, and Smart.
The source is accepted only if one of the tiers finds a match.

## Build

```sh
cmake --preset build
cmake --build --preset build
```

On Windows, use `build-win` in an x64 Visual Studio developer shell. The
executable lands in `out/bin/` on Linux or `out/bin-win/` on Windows. Python and
the decompilers are built into the executable, which uses the platform’s shared
compiler runtime. [Build instructions](BUILDING.md) · [Releases](https://github.com/empireo-dev/nxscriptpp/releases)

## Project layout

| Directory | Contents                                                       |
| --------- | -------------------------------------------------------------- |
| `src/`    | CLI, worker pool, IPC, terminal UI, and conversion pipeline    |
| `lib/`    | Bundled library sources and embedded Python resources          |
| `tests/`  | Native tests for conversion, verification, and worker recovery |
| `docs/`   | Design notes and verifier internals                            |

[Project license](LICENSE) · [Vendored decompiler pin](lib/pycdc/SOURCE.json)
