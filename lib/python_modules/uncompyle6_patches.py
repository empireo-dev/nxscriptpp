# Targeted repairs for the bundled uncompyle6 3.2.6 Python 2.7 parser.
# Installed lazily in memory; the upstream source archive stays pristine.

_installed = False
_TRY_ELSE = ('tryelsestmt', 'tryelsestmtl', 'tryelsestmtc')


def _instructions(tree):
    from uncompyle6.scanners.tok import Token
    pending = [tree]
    while pending:
        node = pending.pop()
        if isinstance(node, Token):
            yield node
        else:
            pending.extend(reversed(node))


def _jump_target(token):
    if token.kind == 'JUMP_FORWARD':
        # Token.attr retains the relative operand; offset is the opcode address.
        return token.offset + 3 + token.attr
    if token.kind in ('JUMP_ABSOLUTE', 'JUMP_BACK', 'CONTINUE'):
        return token.attr
    return None


def _shared_handler_exit(handler):
    instructions = _instructions(handler)
    first = next(instructions, None)
    if first is None:
        return False
    # The first handler token is the successful try's jump over the handlers.
    normal_exit = _jump_target(first)
    if normal_exit is None:
        return False
    # A genuine else is entered by success alone. If an exception-handler jump
    # reaches that same address, it is a shared continuation, not an else suite.
    return any(_jump_target(token) == normal_exit for token in instructions)


def install():
    global _installed
    if _installed:
        return
    from uncompyle6.parsers.parse27 import Python27Parser
    original_customize = Python27Parser.customize_grammar_rules
    original_reduce = Python27Parser.reduce_is_invalid

    def customize(self, tokens, customize):
        original_customize(self, tokens, customize)
        for kind in _TRY_ELSE:
            self.check_reduce[kind] = 'AST'

    def reduce(self, rule, ast, tokens, first, last):
        if rule[0] in _TRY_ELSE and _shared_handler_exit(ast[3]):
            # Let the parser choose try_except followed by ordinary statements.
            # Reject the AST interpretation; never repair text by unindenting it.
            return True
        return original_reduce(self, rule, ast, tokens, first, last)

    Python27Parser.customize_grammar_rules = customize
    Python27Parser.reduce_is_invalid = reduce
    _installed = True
