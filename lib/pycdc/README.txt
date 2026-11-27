pycdcplus / Decompyle++
======================

Fork: https://github.com/empireo-dev/pycdcplus
Original upstream: https://github.com/zrax/pycdc
Original authors: Michael Hansen and Darryl Pogue; additional upstream credits
are preserved in the bundled README.markdown.
License: GNU GPL version 3; LICENSE and all upstream notices are retained.

SOURCE.json records the exact fork commit, local source archive and SHA256.
The archive is produced with git archive and contains the fork's committed tree,
including its license, credits and PATCHES.md migration ledger. No build-time
source patching is performed. Ordinary builds do not download pycdcplus.

The fork owns the loader, AST decompiler, numeric renderer and all migrated
repairs. Its CMake exports the resident static-library target Pycdc::Pycdc.
Command-line tools are disabled by default when embedded in nxscriptpp.
Application adapters, verification, fallback routing and benchmarks remain here.

To use the sibling checkout during development, configure nxscriptpp with:
  cmake --preset build -DNXSCRIPTPP_PYCDCPLUS_SOURCE_DIR=/path/to/pycdcplus

To bundle a new committed revision (working-tree changes are excluded):
  python3 tools/update_pycdcplus.py --source /path/to/pycdcplus --revision HEAD
  cmake --preset build -DNXSCRIPTPP_PYCDCPLUS_SOURCE_DIR=

The update helper regenerates SOURCE.json and replaces the previously pinned
fork archive. Commit those nxscriptpp changes together when ready to distribute.
It does not commit, fetch or push either repository.

The worker recompiles and verifies output before accepting it. Module data,
intern tables and ASTs are per-script. Calls within one process are serialized;
the application adapter resets decompiler globals before and after each call.
