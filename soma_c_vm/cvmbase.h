#ifndef SOMA_C_VM_CVMBASE_H
#define SOMA_C_VM_CVMBASE_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* CVMBaseObject: C struct holding the 5 VM fields.
 * Python VM class inherits from this when SOMA_BACKEND=c.
 * Fields exposed via tp_members (T_OBJECT_EX) so CPython 3.14 specialises
 * to LOAD_ATTR_SLOT / STORE_ATTR_SLOT — direct offset-based access. */
typedef struct {
    PyObject_HEAD
    PyObject *al;                /* Python list (Accumulator List) */
    PyObject *store;             /* Store object */
    PyObject *register_obj;      /* Register object (C keyword, hence _obj suffix) */
    PyObject *current_block;     /* Block or None */
    PyObject *loaded_extensions; /* set */
} CVMBaseObject;

extern PyTypeObject CVMBaseType;

/* Type check macro */
#define CVMBase_Check(op) PyObject_TypeCheck((op), &CVMBaseType)

/* Accessor macros — return borrowed references.
 * Callers must Py_INCREF if they need to hold across mutation. */
#define CVMBase_GET_AL(vm)               (((CVMBaseObject *)(vm))->al)
#define CVMBase_GET_STORE(vm)            (((CVMBaseObject *)(vm))->store)
#define CVMBase_GET_REGISTER(vm)         (((CVMBaseObject *)(vm))->register_obj)
#define CVMBase_GET_CURRENT_BLOCK(vm)    (((CVMBaseObject *)(vm))->current_block)
#define CVMBase_GET_LOADED_EXTENSIONS(vm)(((CVMBaseObject *)(vm))->loaded_extensions)

/* Setter macros — handle refcounting.
 * These steal a reference to the new value (caller must have already INCREF'd)
 * and release the old value. */
#define CVMBase_SET_REGISTER(vm, val) do {          \
    PyObject *_old = CVMBase_GET_REGISTER(vm);      \
    ((CVMBaseObject *)(vm))->register_obj = (val);   \
    Py_XDECREF(_old);                               \
} while (0)

#define CVMBase_SET_CURRENT_BLOCK(vm, val) do {     \
    PyObject *_old = CVMBase_GET_CURRENT_BLOCK(vm); \
    ((CVMBaseObject *)(vm))->current_block = (val);  \
    Py_XDECREF(_old);                               \
} while (0)

/* Initialisation (call during module init, after Store_Init and Register_Init) */
int CVMBase_Init(PyObject *module);

#endif /* SOMA_C_VM_CVMBASE_H */
