# pycdc numeric rendering patch

The patch is applied by `third_party/pycdc/numeric_patches.cmake` to extracted
build-tree files only. The pinned upstream archive and SHA-256 remain unchanged.
The helper is `third_party/pycdc/numeric_render.h`; the two replacement templates
are numeric_cases.inc and numeric_repr.inc. Reconfiguration updates the patched
blocks from those templates without repeatedly changing the files. The helper uses
C++17 locale-independent char conversion (the application already requires C++23).

## Rendering rules

| Marshal form | Behavior |
| --- | --- |
| i: signed 32-bit int | Exact decimal, with negative values parenthesized |
| I: legacy signed 64-bit int | Reconstruct the original signed 64-bit value from its words; print unsuffixed decimal so Python uses the platform-appropriate int/long type |
| l: explicit arbitrary-precision long | Convert base-2^15 digits to hexadecimal using unsigned arithmetic; keep L for Python 2, including small longs and zero |
| f / g: textual / binary float | Parse textual values independently of locale; print max_digits10 significant digits and retain a decimal point or exponent |
| x / y: textual / binary complex | Preserve both component values, precision and zero signs with literal-only expressions |
| T / F: booleans | Existing True/False spelling retained; see the Python 2 limitation below |

Parentheses protect negative numeric constants when embedded in expressions such
as an exponentiation base. No post-processing tries to match rounded output back
to original bytecode constants. The original values are still available at the
point where the renderer produces source.

Infinities use overflow literals, such as 1e10000, rather than a float() call.
Complex expressions likewise avoid complex() calls. Thus shadowed built-in names
do not change these numeric values. Signed-zero cases are handled explicitly;
Python's direct -2j syntax and unary negation of (2j) have different real zero signs.

Malformed legacy numeric text, invalid long digits and INT_MIN long lengths reject
instead of silently printing an incorrect value. This is not a complete hardening
of the upstream marshal reader against all malformed inputs.

## Deliberate limitations

**NaNs reject with an explicit error.** Python has no faithful NaN literal for
arbitrary sign, payload and signaling bits. A float('nan') call introduces a name
lookup and cannot preserve all those bits. No verifier relaxation was added.

A complex constant with **both components negative zero** renders as -(0.0j).
That expression produces the exact value, but CPython 2.7.3 leaves its unary
operation unfolded. Our current verifier therefore remains conservative rather
than accepting it as an original LOAD_CONST. Nested compound constants can also
encounter the existing tuple-folding limitation of the verifier.

**True and False are names in Python 2.7 source.** Their ordinary rendering was
checked, but a marshal LOAD_CONST bool cannot automatically be certified as a
source-level name lookup. Tests require the native verifier to reject that
instruction-level substitution. Ordinary LOAD_NAME True/False source behavior
is outside this numeric-constant patch.

## Validation

The numeric regression suite uses the statically embedded **CPython 2.7.3** and
the actual patched pycdc loader/renderer. It checks 12,471 round trips across:

- Every numeric marshal tag, including legacy formats 0 and 2.
- Integer bounds, 64-bit signed bounds, small explicit longs, powers of two and
  arbitrary-size values up to 4,096 bits.
- Integral-valued floats, precision-sensitive values, extrema, subnormals,
  infinities and both zero signs.
- Complex component/sign combinations, including signed zeros and infinities.
- Deterministic randomized binary64 floats and complex values.
- Recursive tuple rendering, hostile decimal-comma C++ locale, shadowed numeric
  constructor names, malformed numeric forms and negative-literal precedence
  through the full pycdc decompiler adapter.

Values and Python types are checked after recompilation/evaluation of these
controlled numeric fixtures; floating components are compared bit-for-bit.
Representable constant cases also pass native code-object verification. The
boolean and double-negative-zero complex limitations are tested as conservative
non-acceptances. Twenty-four NaN forms explicitly reject.

All four CTest suites pass on Linux. Windows code paths remain configured but
were not executed in this environment. The original real-script float regression,
rtt_preset/ws_book_14251.pyc, now passes pycdc verification at tier 1 with this
numeric patch alone.

This step does not change docstring rendering, literal reduction, failure-routing
policy, crash handling, or verifier normalization rules.
