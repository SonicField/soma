#ifndef SOMA_C_VM_DISPATCH_H
#define SOMA_C_VM_DISPATCH_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "runnode.h"

/* Dispatch a single CRunNode.
 * al:           Python list (the Accumulator List)
 * vm:           Python VM object
 * store:        Python Store object (may be StoreObject or Python Store)
 * register_obj: Python Register object (may be RegisterObject or Python Register)
 *
 * Returns 0 on success, -1 on error (with Python exception set). */
int crunnode_dispatch(CRunNodeObject *node, PyObject *al,
                      PyObject *vm, PyObject *store,
                      PyObject *register_obj);

#endif /* SOMA_C_VM_DISPATCH_H */
