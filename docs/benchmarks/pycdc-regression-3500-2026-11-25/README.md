# Fixed pycdc regression corpus: 3,500 scripts

This is the good-file regression set requested for checking future pycdcplus
patches. Rerun all 3,500, alongside the relevant failure pool, before accepting a
patch. Small targeted anchors alone do not replace this check.

The manifest selects from the 7,414 pycdc successes in the 10,000-input audit.
Sort those successes by encrypted size/name, split into ten equal-sized buckets,
and sample 350 from each with seed 20261125. Every selected file has its original
SHA256, prepared-bytecode SHA256, embedded path and cached bytecode location.
The selection is fixed, rather than resampled for each change.

The current-fork baseline (`f1fa9c6ce4c1bee8310ded2824789322c2ff2155`) verifies
**3,500/3,500 through pycdc**, with no fallback, crashes, timeouts or memory
failures. Successful tiers: 3,291 / 80 / 129. Dispatch took 39.38 seconds;
monitored peak group RSS was 228.41 MiB. The audit used one worker, a 512 MiB
address-space limit, a 768 MiB group watchdog and recycling after 32 jobs.

Actual prepared scripts and verified outputs are retained under
`build/audits/pycdc-regression-3500-baseline-2026-11-25/in` and `out`.
Documentation keeps metadata and compressed evidence rather than script source.
Missing prepared caches can be rebuilt from the original hashed encrypted files.

From the nxscriptpp root, after building a candidate fork:

```sh
python3 tools/audit_decompilation.py run \
  --manifest docs/benchmarks/pycdc-regression-3500-2026-11-25/manifest.json \
  --work-dir build/audits/pycdc-good-NEXT --backend pycdc \
  --workers 1 --memory-mib 512 --total-memory-mib 768 --recycle-after 32
```

Require 3,500 pycdc acceptances and zero failures. Keep each run directory new.
The generator-expression patch's combined audit checks this same set together
with all 2,586 previously failing pycdc modules.
