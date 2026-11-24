Embedded Python modules
=======================

Vendored pure-Python sources, copied without modifications from the installed
Python 2.7 distributions supplied in the workspace:
  uncompyle6 3.2.6 (https://pypi.org/project/uncompyle6/3.2.6/)
  xdis 3.9.1 (https://pypi.org/project/xdis/3.9.1/)
  spark-parser 1.8.9 (https://pypi.org/project/spark-parser/1.8.9/)
  click 7.1.2 (https://pypi.org/project/click/7.1.2/)

The archive includes package sources, distribution metadata and available license
files. Source-level copyright/license notices are retained, including GPL-2.0-or-later,
GPL-3.0-or-later, MIT and BSD notices. COPYING-GPL-3.0 supplies the compatible GPL
license text. CPython standard-library sources and licensing remain in the separate
pristine Python-2.7.3.tgz archive.

python_modules.tar.gz SHA-256: 766ffd00121ddc1b685e1c12aea9ec2effddf69c4f996b72be5321817d76283c

runtime.py and bootstrap.py are nxscriptpp integration code, not upstream patches.
The fallback calls uncompyle6's in-memory code-object API. Its old verifier is NOT
used; verification is staged native C++ in worker/tools/verify.cpp.

Regenerate worker/tools/python_resources.h with:
  python3 tools/generate_python_resources.py
Use --check to verify it. Normal builds use the checked-in resource header without
Python 3 or network access. Resources are decompressed once per worker and imported
in memory; no interpreter, module files or secondary executable is extracted at runtime.
The importer clears sys.path, so local/site packages cannot supply missing modules.
