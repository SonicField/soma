# SOMA Python tools package
#
# Automatic backend selection: uses C extension when available,
# falls back to pure Python implementation otherwise.

try:
    from soma_c import lex, parse, LexError, ParseError, Token, TokenKind
    _BACKEND = "C"
except ImportError:
    from soma.lexer import lex, Token, TokenKind, LexError
    from soma.parser import parse, ParseError
    _BACKEND = "Python"


def get_backend():
    """Return the active backend: 'C' or 'Python'."""
    return _BACKEND


__all__ = ["lex", "parse", "LexError", "ParseError", "Token", "TokenKind", "get_backend"]
