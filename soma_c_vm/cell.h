#ifndef SOMA_C_VM_CELL_H
#define SOMA_C_VM_CELL_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* CellObject: a Cell in the hierarchical graph.
 * value: any Python object (payload)
 * children: Python dict mapping str -> CellObject */
typedef struct {
    PyObject_HEAD
    PyObject *value;     /* The payload (any Thing) */
    PyObject *children;  /* Python dict of str -> Cell */
} CellObject;

/* CellRefObject: reference to a Cell.
 * cell_obj: borrowed reference to a CellObject (held as strong ref) */
typedef struct {
    PyObject_HEAD
    PyObject *cell_obj;  /* The Cell being referenced */
} CellRefObject;

/* Type objects */
extern PyTypeObject CellType;
extern PyTypeObject CellRefType;

/* Type check macros — exact type match (these types have no subclasses).
 * Py_IS_TYPE compiles to a single pointer comparison. */
#define Cell_Check(op) Py_IS_TYPE((op), &CellType)
#define CellRef_Check(op) Py_IS_TYPE((op), &CellRefType)

/* Initialisation functions (call during module init) */
int Cell_Init(PyObject *module);
int CellRef_Init(PyObject *module);

/* Inline accessors for Cell fields - the performance win over Rust.
 * These are direct pointer dereferences, no function call, no borrow check. */

/* Get cell->value. Returns borrowed reference. */
static inline PyObject *Cell_GET_VALUE(PyObject *cell) {
    return ((CellObject *)cell)->value;
}

/* Set cell->value. Steals a reference to val. */
static inline void Cell_SET_VALUE(PyObject *cell, PyObject *val) {
    PyObject *old = ((CellObject *)cell)->value;
    ((CellObject *)cell)->value = val;
    Py_XDECREF(old);
}

/* Get cell->children. Returns borrowed reference. */
static inline PyObject *Cell_GET_CHILDREN(PyObject *cell) {
    return ((CellObject *)cell)->children;
}

/* Get cellref->cell_obj. Returns borrowed reference. */
static inline PyObject *CellRef_GET_CELL(PyObject *ref) {
    return ((CellRefObject *)ref)->cell_obj;
}

/* Follow a CellRef: if obj is a CellRef (C type), return the inner cell.
 * Otherwise return obj unchanged. Returns borrowed reference. */
static inline PyObject *follow_cellref_if_needed(PyObject *obj) {
    if (CellRef_Check(obj)) {
        return ((CellRefObject *)obj)->cell_obj;
    }
    return obj;
}

/* Create a new Cell with Void value. Returns new reference or NULL on error. */
PyObject *Cell_NewVoid(void);

#endif /* SOMA_C_VM_CELL_H */
