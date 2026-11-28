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

runtime.py, bootstrap.py and uncompyle6_patches.py are nxscriptpp integration
code; the bundled upstream package sources remain unmodified.
The fallback calls uncompyle6's in-memory code-object API. Its old verifier is NOT
used; verification is staged native C++ in worker/tools/verify.cpp.

On lazy import, runtime.py replaces uncompyle6's docstring renderer with an exact
escaped-literal renderer. Upstream expands tabs, normalizes CR/LF and reindents
multiline documentation; those presentation changes alter the actual __doc__
constant. The override preserves all whitespace, quotes, backslashes, byte values
and Unicode characters. Explicit b/u prefixes preserve the type, including under
"from __future__ import unicode_literals". A tuple-rendering override preserves
byte-string types in nested constant tuples under that same future directive.
These overrides change imported functions in memory; the vendored archive and
installed/site packages are never modified.

On lazy fallback initialization, uncompyle6_patches.py adds a Python 2.7 parser
reduction check. A candidate try/else is rejected if an exception-handler jump
reaches the same target as the successful try's jump. That address is a shared
continuation, so the existing try/except + following-statements grammar must be
used instead. Genuine success-only else clauses remain available. This changes
AST selection rather than rewriting source indentation. Original parser checks
and native verification remain in force. See docs/design/decompilation.md.

The integration reads code_deparse's complete output stream. The convenience
API deparse_code2str returns only the body text and drops the separately emitted
module docstring in this pinned version. Each call uses a fresh code_objects map.

With NXSCRIPTPP_BUILD_TESTS enabled, decompiler_string_rendering recompiles both
backends' output with embedded CPython 2.7.3 and checks it with the unchanged native
verifier. Fixtures cover module/class/function/method/nested-function docs,
ordinary strings and nested tuples, every byte value, Unicode including surrogate
and supplementary characters, quotes/backslashes, mixed indentation, tabs,
CR/LF/CRLF, empty strings and the unicode_literals future directive. The pycdcplus
cases also check that valid UTF-8 byte strings and docstring tabs appear as text.

Both runtime.py and uncompyle6_patches.py are included in the resource header.
Regenerate worker/tools/python_resources.h with:
  python3 tools/generate_python_resources.py
Use --check to verify it. Normal builds use the checked-in resource header without
Python 3 or network access. Resources are decompressed once per worker and imported
in memory; no interpreter, module files or secondary executable is extracted at runtime.
The importer clears sys.path, so local/site packages cannot supply missing modules.

Large literal expressions
-------------------------
The literal compaction algorithm is implemented natively in
worker/tools/literal_compaction.cpp, adapted from nxscript's reference logic.
LICENSE-literal27.txt retains its MIT notice. No Python compaction module is
bundled. The Python/decompiler archives stay unchanged.

The C++ helper scans fallback inputs, recognizes construction expressions of
at least 384 bytecode bytes, recursively handles nested code, and renders the
expressions from a native tree. CPython's C-API repr formats supported exact
scalar types; no inspected expression is executed. Jumps/line offsets are
relocated and expressions entered by a jump are skipped. Placeholder names are
checked against original constants for collisions. Restoration scans Python
string tokens and skips comments and unrelated strings; missing markers fail.

PythonTools::decompile passes the temporary code object directly to uncompyle6,
restores expressions in C++, and compiles/verifies against the ORIGINAL payload.
On compact rendering, restoration, compilation or verification failure it tries
the independently verified ordinary candidate. Inputs with no replacements use
the ordinary result directly. Only verified source is returned.

There is no additional processing timeout; an ordinary retry can still be
expensive. Native preprocessing has instruction/constant-work and depth limits.
