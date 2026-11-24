# Embedded Python 2.7 helpers. Scripts are compiled and inspected, never executed.
import sys, marshal, types


def compile_source(source, filename):
    return marshal.dumps(compile(source, filename, 'exec', 0, True), 2)


def load_code(payload):
    code = marshal.loads(payload)
    if not isinstance(code, types.CodeType):
        raise ValueError('expected a Python 2.7 code object')
    return code


def _literal(value):
    if isinstance(value, str):
        # Explicit b/u prefixes preserve types even with unicode_literals.
        return 'b' + repr(value)
    if isinstance(value, tuple):
        items = ', '.join(_literal(item) for item in value)
        return '(' + items + (',' if len(value) == 1 else '') + ')'
    return repr(value)


def _print_tuple(walker, values):
    # Keep upstream's readable wrapping, but render nested strings with types.
    column = len(walker.f.getvalue().rsplit('\n', 1)[-1]) + 1
    indent = ' ' * column
    walker.write('(')
    separator = ''
    for value in values:
        text = _literal(value)
        walker.write(separator, text)
        column += len(separator) + len(text)
        if column > 80:
            separator = ',\n' + indent
            column = 0
        else:
            separator = ', '
    if len(values) == 1:
        walker.write(',')
    walker.write(')')


def _print_docstring(walker, indent, value):
    # Docstrings are ordinary constants: pretty-printing their indentation
    # changes __doc__. repr keeps every character, including CR/LF and tabs.
    if not isinstance(value, basestring):
        return False
    walker.println(indent, _literal(value))
    return True


def fallback_source(code):
    # Import lazily: compilation and the fast path do not import the decompiler.
    from nxscriptpp_uncompyle6 import install
    install()
    from uncompyle6.semantics import helper, make_function, pysource
    # These modules import the helper by value; replace all three references.
    # Imports stay cached, and the pristine bundled package is never rewritten.
    helper.print_docstring = _print_docstring
    make_function.print_docstring = _print_docstring
    pysource.print_docstring = _print_docstring
    pysource.SourceWalker.pp_tuple = _print_tuple
    from StringIO import StringIO
    output = StringIO()
    # .text/deparse_code2str omits the separately emitted module docstring.
    # Read the complete output stream, as uncompyle6's CLI does.
    pysource.code_deparse(code, out=output, version=2.7,
                          code_objects={})
    source = output.getvalue()
    if isinstance(source, unicode):
        source = source.encode('utf-8')
    if not source.strip():
        raise ValueError('uncompyle6 returned empty source')
    if any(ord(char) >= 128 for char in source):
        source = '# coding: utf-8\n' + source
    return source
