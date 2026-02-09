#ifndef SOMA_C_LEXER_H
#define SOMA_C_LEXER_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* Lex a source string into a list of tokens
 *
 * Args:
 *   self: module reference (unused)
 *   args: Python args tuple containing (source: str)
 *
 * Returns:
 *   List of Token objects, or NULL on error
 */
PyObject* soma_c_lex(PyObject* self, PyObject* args);

#endif /* SOMA_C_LEXER_H */
