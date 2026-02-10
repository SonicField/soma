#ifndef SOMA_C_VM_CBUILTIN_H
#define SOMA_C_VM_CBUILTIN_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* C function pointer type for builtins.
 * al: the Accumulator List (Python list, borrowed ref)
 * vm: the VM object (borrowed ref)
 * Returns 0 on success, -1 on error (with exception set). */
typedef int (*CBuiltinFn)(PyObject *al, PyObject *vm);

typedef struct {
    PyObject_HEAD
    PyObject *name;     /* Python str for repr */
    CBuiltinFn fn;      /* C function pointer */
} CBuiltinBlockObject;

extern PyTypeObject CBuiltinBlockType;

#define CBuiltinBlock_Check(op) PyObject_TypeCheck((op), &CBuiltinBlockType)

/* Factory: create a CBuiltinBlock. name is a C string, fn is the C function. */
PyObject *CBuiltinBlock_New(const char *name, CBuiltinFn fn);

/* Initialise type (call during module init) */
int CBuiltinBlock_Init(PyObject *module);

/* Populate C builtins into a Store's root dict.
 * Call this from Store_populate_builtins for builtins we have ported to C. */
int CBuiltinBlock_populate(PyObject *store_root);

#endif
