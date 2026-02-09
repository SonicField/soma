#ifndef SOMA_C_PARSER_H
#define SOMA_C_PARSER_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* Parse a source string into an AST dict
 *
 * Args:
 *   self: module reference (unused)
 *   args: Python args tuple containing (source: str)
 *
 * Returns:
 *   Dict representing AST, or NULL on error
 */
PyObject* soma_c_parse(PyObject* self, PyObject* args);

#endif /* SOMA_C_PARSER_H */
