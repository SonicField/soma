#ifndef SOMA_C_VM_HELPERS_H
#define SOMA_C_VM_HELPERS_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "cell.h"

/* Cached imports from soma.vm */
PyObject *get_void(void);
PyObject *get_void_class(void);
PyObject *get_cellref_class(void);

/* Raise soma.vm.RuntimeError with formatted message */
PyObject *vm_error(const char *fmt, ...);

/* Forward declarations of type objects not in cell.h */
extern PyTypeObject StoreType;
extern PyTypeObject RegisterType;

/* Check if obj is a VoidSingleton instance (requires Python isinstance call) */
int is_void_singleton(PyObject *obj);

/* Check if obj is a CellRef (ours OR Python's) */
int is_any_cellref(PyObject *obj);

#endif /* SOMA_C_VM_HELPERS_H */
