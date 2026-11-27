# `UgcManager.pyc` recovery

`module/ugc/UgcManager.pyc` was the last unresolved script in the
[previous targeted audit](../pycdcplus-inconclusive-2026-11-27/REPORT.md).
The original encoded `5ab35ef7.enc` contains a zero-distance forward jump
on the true arm of the ternary in `read_audio_base64`. Both NeoX decoders
restore the same instruction sequence. The true arm converts the path,
then falls into the false arm's path load. The following `CALL_FUNCTION`
therefore treats the converted path as its callable.

Stock Python 2.7 compilation of `open(converted_path if condition else
path, 'rb')` produces the same instructions with a single operand
difference. The jump at offset 36 skips the false arm's three-byte
`LOAD_FAST`. The complete module verifies at tier 1 after that correction.

The worker recognizes the function by its instruction bytes and a
fingerprint of the serialized code header and operand tables. For
`decompile` and `unpack`, it corrects the operand in a copy before
decompiling, then verifies the result against that copy. The generated
source carries a comment recording the repair. Raw bytecode extraction
and failure checkpoints preserve the original representation.

The compound test covers the modified jump through `decompile` and
`unpack`, ordinary handling of an already valid copy, and raw opcode
round-tripping of the original malformed bytes.

The production CLI unpacked the original encrypted file. A mocked file
reader confirmed that the recovered function passes both byte and Unicode
paths to `open` correctly. The worker audit replayed all 13 outstanding
scripts and pycdc verified each one. All 12 project tests passed.
[Worker audit summary](summary.json)
