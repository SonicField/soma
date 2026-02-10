#ifndef SOMA_C_VM_COMPILE_H
#define SOMA_C_VM_COMPILE_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* Compile a single AST node to a CRunNode. Returns new reference.
 * node: Python AST node (IntNode, StringNode, BlockNode, etc.)
 * Returns NULL on error. */
PyObject *c_compile_node(PyObject *node);

/* Compile a Program (list of AST statements) to CCompiledProgram.
 * statements: Python list of AST node objects.
 * Returns new reference to CCompiledProgram, or NULL on error. */
PyObject *c_compile_program(PyObject *self, PyObject *args);

#endif /* SOMA_C_VM_COMPILE_H */
