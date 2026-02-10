#ifndef SOMA_C_VM_REGISTER_H
#define SOMA_C_VM_REGISTER_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* RegisterObject: block-local hierarchical Cell graph. */
typedef struct {
    PyObject_HEAD
    PyObject *root;  /* Python dict mapping str -> Cell */
} RegisterObject;

extern PyTypeObject RegisterType;

/* Direct factory — bypasses tp_call/tp_init. Returns new reference. */
PyObject *Register_New(void);

/* Initialisation (call during module init) */
int Register_Init(PyObject *module);

#endif /* SOMA_C_VM_REGISTER_H */
