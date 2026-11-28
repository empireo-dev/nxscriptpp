# Terminal output

In an interactive terminal, nxscriptpp shows overall progress, elapsed time,
an estimated time remaining, and the script and stage each worker is handling.
Folder rows show results by the top-level folder in the **output** tree.
A worker number identifies a slot in the worker pool. Its dot is green and
flashes red for about 200 ms after a failed job.

The current file is relative to the input while reading and to the output
while writing. During decompilation, it shows the script's embedded path when
available. During standalone decryption, it shows the relative `.enc` path.

## Reading the totals

| Label | Meaning |
| --- | --- |
| Good | The run wrote a new output or replaced an existing one. |
| Skip | An existing output was kept, or an archive entry did not contain a script. |
| Fail | The job ended with an error. A source candidate that could not be verified counts as a failure. |
| Decompiled | Outputs accepted from pycdc or uncompyle6. |
| Verified | Those same outputs grouped by the Fast, Medium, or Smart tier that accepted them. |
| `[root]` | Results with an output path directly under the output folder. |
| `[unresolved]` | Failures for which the app could not determine an output path. |

Progress counts completed jobs, including skips and failures. The estimate
appears once enough jobs have finished and adjusts to recent throughput.
Files that need the fallback decompiler can take longer than the first ones
in the batch.

## Capturing a run

Redirect standard output to a file for a plain final report. The live display
fits the terminal window, while the final report includes every folder and
error. Set `NO_COLOR` to disable color in an interactive terminal.

```sh
nxscriptpp unpack --in unpacked/script --out recovered > unpack-report.txt
```
