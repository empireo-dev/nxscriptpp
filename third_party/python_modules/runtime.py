# Embedded Python 2.7 helpers. Scripts are compiled and inspected, never executed.
import sys, marshal, types


def compile_source(source, filename):
    return marshal.dumps(compile(source, filename, 'exec', 0, True), 2)


def load_code(payload):
    code = marshal.loads(payload)
    if not isinstance(code, types.CodeType):
        raise ValueError('expected a Python 2.7 code object')
    return code


def fallback_source(payload):
    # Import lazily: compilation and the fast path do not import the decompiler.
    from uncompyle6.semantics.pysource import deparse_code2str
    from StringIO import StringIO
    source = deparse_code2str(load_code(payload), out=StringIO(), version=2.7)
    if isinstance(source, unicode):
        source = source.encode('utf-8')
    if not source.strip():
        raise ValueError('uncompyle6 returned empty source')
    if any(ord(char) >= 128 for char in source):
        source = '# coding: utf-8\n' + source
    return source
