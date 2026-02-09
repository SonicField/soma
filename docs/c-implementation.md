# C Lexer/Parser Implementation

SOMA's lexer and parser have been reimplemented as a native C extension module
for improved performance. The system automatically selects the C backend when
available and falls back to the pure Python implementation otherwise.

## Overview

The `soma_c` module provides a complete reimplementation of SOMA's
lexer and parser in C, exposed as a Python extension module. This allows SOMA
programs to parse significantly faster while maintaining full compatibility
with the original Python implementation.

## Architecture

SOMA supports two parallel implementations:

| Backend     | Language | Source Files                  |
|-------------|----------|-------------------------------|
| C Extension | C        | soma_c/*.c                    |
| Fallback    | Python   | soma/lexer.py, soma/parser.py |

The C implementation consists of:

- `lexer.c` - Tokenization of SOMA source code
- `parser.c` - Recursive descent parser producing AST dictionaries
- `token.c` / `token_kind.c` - Token type definitions
- `module.c` - Python C API bindings

## Automatic Backend Selection

The `soma/__init__.py` module handles backend selection transparently:

```python
try:
    from soma_c import lex, parse, LexError, ParseError
    _BACKEND = "C"
except ImportError:
    from soma.lexer import lex, Token, TokenKind, LexError
    from soma.parser import parse, ParseError
    _BACKEND = "Python"
```

When the C extension is available, it is preferred. If import fails (e.g., the
extension was not built), the pure Python fallback is used seamlessly.

## API Reference

Both backends expose an identical API:

| Function      | Description                                       |
|---------------|---------------------------------------------------|
| lex(source)   | Tokenize source string into list of Token objects |
| parse(source) | Parse source string into AST dictionary           |
| get_backend() | Return active backend: "C" or "Python"            |

### Exceptions

- `LexError` - Raised when tokenization fails
- `ParseError` - Raised when parsing fails

## Building the C Extension

To build and install the C extension:

```bash
cd ~/local/soma
pip install -e .
```

Or to build in-place without installing:

```bash
python setup.py build_ext --inplace
```

The extension is compiled with `-O3` optimization by default.

## Verifying the Active Backend

To check which backend is currently in use:

```python
from soma import get_backend

print(get_backend())  # Prints "C" or "Python"
```

If you see "Python" when you expected "C", verify that the extension was built
successfully by checking for a `soma_c.*.so` file in the project root.

