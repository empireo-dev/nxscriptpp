# Using nxscriptpp

Start with **`unpack`** to recover Python source from an entire folder of
encrypted NeoX scripts. It finds `.nxs` files recursively, decrypts them,
restores standard Python 2.7 bytecode, and decompiles them to verified `.py`
files in the recovered directory tree.

```sh
nxscriptpp unpack --in "unpacked/script" --out "recovered scripts"
```

You can also unpack script archives directly. Use `--install` to find known
script archives in a game installation, or list the archives with `--in`.

```sh
nxscriptpp unpack --install "path/to/Magic Awakened" --out "recovered scripts"
nxscriptpp unpack --in script.npk Documents/script.npk Documents/script_patch.npk --out recovered
```

Use **`pack`** to go the other way. It compiles every `.py` file in a source
tree, applies the NeoX opcode mapping, and encrypts the results as `.nxs`
files.

```sh
nxscriptpp pack --in "recovered scripts" --out packed
```

Give `pack` an existing `.npk` as its output to replace scripts inside that
archive. See [Packing into an archive](#packing-into-an-archive).

The other six commands run individual steps so you can keep or inspect the
intermediate bytecode.

```text
nxscriptpp COMMAND --in PATH --out DIRECTORY [--overwrite]
nxscriptpp unpack --in PATH [PATH ...] --out DIRECTORY [--overwrite]
nxscriptpp unpack --install DIRECTORY --out DIRECTORY [--overwrite]
nxscriptpp pack --in PATH [PATH ...] --out ARCHIVE.npk [--path SCRIPT_PATH]
nxscriptpp {pack|encrypt} --in FILE --out DIRECTORY [--path SCRIPT_PATH] [--overwrite]
nxscriptpp --help
nxscriptpp COMMAND --help
```

On Windows, invoke `nxscriptpp.exe` or give the path to the executable, for
example `.\out\bin-win\nxscriptpp.exe` from the repository root. Quote paths
that contain spaces. [Build instructions](BUILDING.md)

## Windows mouse workflows

Put `nxscriptpp.exe` in the game installation folder.

- **Double-click the executable** to unpack the installation’s known script
  archives. This is equivalent to `nxscriptpp unpack --install . --out ./scripts`.
- **Drag one or more `.npk` files onto the executable** to unpack just those
  archives. For one archive, this is equivalent to
  `nxscriptpp unpack --in archive.npk --out ./scripts`.

Both actions start unpacking immediately. The `scripts` folder is created
next to the executable, and existing output files are skipped. If Windows
opens a new console window, press Enter to close it after reading the result.

## Commands

| Command       | Input             | Output            | What it does                                                                                   |
| ------------- | ----------------- | ----------------- | ---------------------------------------------------------------------------------------------- |
| `unpack`      | NeoX `.nxs` or `.npk`       | Python 2.7 `.py`  | Decrypts, restores standard opcodes, and decompiles to verified source. This is what you need. |
| `pack`        | Python 2.7 `.py` | NeoX `.nxs` or an existing `.npk` | Compiles and encrypts scripts. Writes loose entries or replaces entries in the archive. |
| `decrypt`     | NeoX `.nxs`       | NeoX `.pyc`       | Decrypts the entry and recovers its script path. The opcodes are still NeoX opcodes.           |
| `deobfuscate` | NeoX `.pyc`       | Python 2.7 `.pyc` | Restores standard Python 2.7 opcodes and preserves relative file paths.                        |
| `decompile`   | Python 2.7 `.pyc` | Python 2.7 `.py`  | Recovers source, recompiles it, and saves it after bytecode verification.                      |
| `compile`     | Python 2.7 `.py`  | Python 2.7 `.pyc` | Compiles source with embedded CPython 2.7.3.                                                   |
| `obfuscate`   | Python 2.7 `.pyc` | NeoX `.pyc`       | Applies the NeoX opcode mapping and preserves relative file paths.                             |
| `encrypt`     | NeoX `.pyc`       | NeoX `.nxs`       | Writes an encrypted entry whose filename is derived from its embedded script path.             |

For `unpack --in`, use one type of input per run. List folders, loose `.nxs`
files, or `.npk` archives. Folders are searched only for loose `.nxs` files.
`--install` looks for known script archives and ignores loose scripts.
If an older version saved loose scripts as `.enc`, rename them to `.nxs` before
running `unpack` or `decrypt`.

## Options

| Option               | Commands                | Meaning                                                                                                                                                                           |
| -------------------- | ----------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `-h`, `--help`       | Global and all commands | Prints general or command-specific help and exits.                                                                                                                                |
| `--in PATH` | All commands | An existing file or directory. `pack` also takes a list of `.py` files. With `unpack`, list paths of the same type or use `--install` instead. |
| `--install DIRECTORY` | `unpack` | Find known script archives in a game installation. Use this in place of `--in`. |
| `--out PATH` | All commands | Required for explicit commands. An output directory, or an existing `.npk` file for `pack`. An output directory must be outside a loose input tree. With `--install`, it may be inside the installation. |
| `--overwrite` | All commands | Replaces existing loose output files. Packing into an archive replaces the matched entries automatically. |
| `--path SCRIPT_PATH` | `pack`, `encrypt` | For a single input file, set its embedded path or select an entry to replace in an archive. Use a path like `ui/item.py` that starts with a folder name, uses forward slashes, and ends in `.py`. Other forms produce a syntax warning. |

## Examples

Keep the intermediate bytecode to inspect each step separately.

```sh
nxscriptpp decrypt --in extracted/entry.nxs --out neox-bytecode
nxscriptpp deobfuscate --in neox-bytecode --out stock-bytecode
nxscriptpp decompile --in stock-bytecode --out recovered
```

Compile, obfuscate, and encrypt as separate steps.

```sh
nxscriptpp compile --in source --out stock-bytecode
nxscriptpp obfuscate --in stock-bytecode --out neox-bytecode
nxscriptpp encrypt --in neox-bytecode --out packed
```

Pack one script with an explicit embedded path and replace any prior output.

```sh
nxscriptpp pack --in edited/item.py --path ui/item.py --out packed --overwrite
```

## Packing into an archive

Use a copy of the archive you want to update. `pack` edits the `.npk` in place,
and interrupting the write can damage it. Close the game before updating an
archive in its installation.

```sh
# Replace one script by its path in the archive.
nxscriptpp pack --in edited.py --path ui/item.py --out scripts.npk

# Replace several scripts using their paths.
nxscriptpp pack --in edited/ui/item.py edited/ui/menu.py --out scripts.npk

# Replace scripts by their paths relative to the source folder.
nxscriptpp pack --in edited --out scripts.npk
```

Each script must already exist in the archive. For individual files, the
longest matching suffix of the input path wins. Use `--path` to select the
entry explicitly when packing one file. Folder input matches paths relative
to that folder. Path matching is case-sensitive.

The app checks every target and compiles the whole batch before writing.
It preserves each script’s embedded path and the archive entry’s compression
and scrambling settings, then reads the changed entries back to verify them.
Identical entries are left in place. The update does not use or modify
`resdb`.

## Output paths

Inside a NeoX archive, encrypted scripts use hashed filenames in a flat list.
The original script path, such as `ui/item.py`, is stored inside the encrypted
Python bytecode. Removing encryption reveals the path, which nxscriptpp uses
to rebuild the directory tree on disk.

When unpacking archives directly, all scripts go into one output tree
without an archive-name prefix. If archives share an entry ID, the highest
game mount priority wins. Archives with unrecognized names use their order
in `--in` after known mounts.

### Removing encryption - path is restored

1. `decrypt` and `unpack` recover the script path from the bytecode and write
   the file at that path. If the `.nxs` file was in a subfolder, that subfolder
   stays at the start of the output path.
2. `decrypt` removes the recovered script path from the bytecode it saves.
3. If the `.nxs` file was in a subfolder, `decrypt` stores that folder in the
   bytecode instead. This record is lost when you decompile to source.

### Adding encryption - path is saved to file

1. `pack` takes the script’s path from the input tree and stores it in the
   bytecode before encrypting it.
2. With a directory output, `pack` writes all encrypted files directly into
   that directory in one flat list. With an archive output, it replaces the
   matching entries inside the archive.
3. If you start from bytecode with a saved folder, `encrypt` puts the `.nxs`
   file in that subfolder of the output folder.

`compile` and `decompile` keep the input-relative tree and change the file
extension. `obfuscate` and `deobfuscate` keep the path and extension.

## Progress and exit status

The live terminal dashboard shows the worker pool, processing stages, progress,
and ETA. Redirected output uses a plain report. The final summary distinguishes
new outputs, skipped files, and failures.

| Exit code        | Meaning                                                                                                                                                  |
| ---------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `0`              | Successful completion, including help, skipped outputs, or a run with no matching files.                                                                 |
| `1`              | At least one job failed or the run encountered an application error.                                                                                     |
| CLI11 error code | Invalid command line. Common values are `105` for validation errors, `106` for a missing required command or option, and `109` for unexpected arguments. |
