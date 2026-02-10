#ifndef SOMA_C_VM_STORE_H
#define SOMA_C_VM_STORE_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* StoreObject: global hierarchical Cell graph. */
typedef struct {
    PyObject_HEAD
    PyObject *root;  /* Python dict mapping str -> Cell */
} StoreObject;

extern PyTypeObject StoreType;

/* Initialisation (call during module init) */
int Store_Init(PyObject *module);

/* Traversal helpers used by both Store and Register */

/* Get cell at path without creating. Returns new reference or NULL.
 * Sets *out to the cell if found, NULL if not found. Returns 0 on success,
 * -1 on error. */
int store_get_cell(PyObject *root_dict, PyObject *components,
                   Py_ssize_t start_idx, PyObject **out);

/* Get or create cell at path with auto-vivification.
 * Returns new reference to the cell, or NULL on error. */
PyObject *store_get_or_create_cell(PyObject *root_dict, PyObject *components,
                                    Py_ssize_t start_idx);

/* Delete cell at path. Returns 0 on success, -1 on error. */
int store_delete_cell(PyObject *root_dict, PyObject *components,
                      Py_ssize_t start_idx);

#endif /* SOMA_C_VM_STORE_H */
