# Investigation only: preserve original docs and apply the reference literal helper.
def fallback_source(payload):
    from uncompyle6.semantics.pysource import deparse_code2str
    import uncompyle6.semantics.helper as helper
    import uncompyle6.semantics.pysource as pysource
    import uncompyle6.semantics.make_function as make_function
    from StringIO import StringIO
    from _literal27 import reduce_literals, expand_literals
    def exact_doc(self, indent, doc):
        if not isinstance(doc, basestring):
            return False
        self.println(indent, repr(doc))
        return True
    helper.print_docstring = exact_doc
    pysource.print_docstring = exact_doc
    make_function.print_docstring = exact_doc
    original = load_code(payload)
    compact, replacements = reduce_literals(original)
    source = deparse_code2str(compact, out=StringIO(), version=2.7, code_objects={})
    if isinstance(source, unicode): source = source.encode('utf-8')
    source = expand_literals(source, replacements)
    if any(ord(ch) >= 128 for ch in source): source = '# coding: utf-8\n' + source
    return source
