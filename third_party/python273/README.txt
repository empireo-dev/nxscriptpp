CPython 2.7.3
=============

Python-2.7.3.tgz is the unchanged source archive supplied from
HPMA_PROJECT/tools. It is kept in the repository; Python needs no download.
SHA256: d4c20f2b5faf95999fd5fecb3f7d32071b0820516224a6d2b72932ab47a1cb8e

CMake extracts it into the build tree and builds Python273::Python as a static
library. The original source, Lib directory, and licensing notices remain in
the archive. No prebuilt library or interpreter executable is vendored.

Linux uses upstream configure only to generate platform headers, then compiles
with CMake/Ninja. Windows uses PC/pyconfig.h and MSVC (or clang-cl). The core
compiler and marshal implementation are unchanged. config.c selects the builtin
modules. Additional builtin modules can be linked when needed; no optional extension
DLLs or shared objects are built by this target.

The Python standard library is not yet embedded in the executable. Its resource
packaging belongs with verification/decompiler integration; linking the core
alone does not bundle Lib or third-party Python packages.

Build reference: python-cmake-buildsystem, archived v2.7 branch:
https://github.com/python-cmake-buildsystem/python-cmake-buildsystem/tree/v2.7

Modern MSVC/UCRT compatibility replaces the removed private __pioinfo access
in a generated build-tree copy of posixmodule.c. See windows_crt.h and CPython
issue 25759. The vendored archive and Python compiler/marshal sources are not
modified. Linux is build-checked; Windows requires verification on Windows.
