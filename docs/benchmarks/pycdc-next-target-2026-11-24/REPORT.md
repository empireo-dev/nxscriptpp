# Next pycdc target: explicit relative import levels — 2026-11-24

## Finding

IMPORT_NAME processing pops and discards the Python import-level operand (the source explicitly says `Level -- we don't care`). Python 2.7 uses positive values for explicit relative imports. Dropping this value changes an explicit relative import into an absolute import, or emits invalid syntax when the module name is empty.

For example, `from . import guide_utils` currently becomes `from  import guide_utils`. `from .BattleEnginePVP import BattleEnginePVP` loses its leading dot, and recompilation changes LOAD_CONST 1 to LOAD_CONST 0 for IMPORT_NAME. These are actual meaning changes, not a verifier normalization opportunity.

## Scope and experiment

Static inspection of the saved 1,000-file input sample found **159 files** containing **207 explicit-relative import sites**. None currently passes directly through pycdc: 152 are accepted through uncompyle6, seven are rejected by both routes.

A temporary C++ prototype preserves positive import levels by adding the corresponding dot prefix to the import-name AST. It does not mutate the bytecode or name pool. The prototype was tested on all 159 affected files using the current pycdc repairs and unchanged CPython 2.7.3 compiler/native verifier:

| Result | Files |
| --- | ---: |
| Verified directly through pycdc | 87 |
| Compiled but verification rejected | 60 |
| Backend or generated-source compilation error | 12 |

Of the 87 accepted outputs, 86 previously required uncompyle6 and one (567e2dfa.enc, module/guide/action/guide_action_121.pyc; see prepared.tsv for canonical embedded path) previously failed. Thus the projected full-sample totals are **676 direct pycdc outputs** (589 + 87) and **959 accepted overall** (958 + 1), assuming no regression outside the tested subset. These are focused prototype results, not a new production batch. The remaining 72 import-bearing files have additional defects; preserving the import level alone does not fix them.

## Proposed implementation

Preserve the level in ASTImport rather than discarding it. Render the correct number of leading dots consistently for ordinary from-imports, module-empty relative imports, aliases, multiple imported names and star imports. Keep absolute level 0 and Python 2's implicit-import level -1 distinct. Do not blindly prefix plain `import` statements or change the module's future flags. Handle unsupported/malformed level values by throwing through the existing fallback path.

Before integration, add direct round-trip fixtures for levels 0, 1, 2 and -1, empty/module/dotted names, aliases, multiple names, star imports and imports nested in functions. Verify decorator/body changes remain independent. Apply the patch only in the build tree, leaving the archive pristine; rerun the full 1,000-file sample and retain the original bytecode as the acceptance authority.

The checked-in .patch is an experimental implementation for studying the target. Its temporary dot-prefix encoding and provisional depth cap are not a substitute for complete AST-level representation and tests. Production was not changed in this investigation.

## Secondary target tested

Function decorators were also prototyped (retaining function nodes through decorator calls and emitting proper decorated definitions). Combining that with relative-import preservation did not accept additional files among the 42 current full failures. Several initial decorator mismatches then exposed argument/local-layout or body-control-flow errors. This makes relative imports the clearer next isolated target with a measured immediate benefit.
