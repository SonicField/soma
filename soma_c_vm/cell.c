#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <structmember.h>
#include "cell.h"
#include "helpers.h"

/* ==================== CellObject ==================== */

static int Cell_init(CellObject *self, PyObject *args, PyObject *kwds) {
    static char *kwlist[] = {"value", NULL};
    PyObject *value = NULL;

    if (!PyArg_ParseTupleAndKeywords(args, kwds, "|O", kwlist, &value))
        return -1;

    /* Default to Void if no value or None given */
    if (value == NULL || value == Py_None) {
        value = get_void();
        if (!value) return -1;
    } else {
        Py_INCREF(value);
    }

    Py_XDECREF(self->value);
    self->value = value;

    /* Create empty children dict */
    PyObject *children = PyDict_New();
    if (!children) {
        return -1;
    }
    Py_XDECREF(self->children);
    self->children = children;

    return 0;
}

static void Cell_dealloc(CellObject *self) {
    Py_XDECREF(self->value);
    Py_XDECREF(self->children);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *Cell_repr(CellObject *self) {
    PyObject *value_repr = PyObject_Repr(self->value);
    if (!value_repr) return NULL;
    PyObject *result = PyUnicode_FromFormat("Cell(value=%U)", value_repr);
    Py_DECREF(value_repr);
    return result;
}

/* Getter/setter for value */
static PyObject *Cell_get_value(CellObject *self, void *closure) {
    (void)closure;
    Py_INCREF(self->value);
    return self->value;
}

static int Cell_set_value(CellObject *self, PyObject *value, void *closure) {
    (void)closure;
    if (value == NULL) {
        PyErr_SetString(PyExc_TypeError, "Cannot delete Cell.value");
        return -1;
    }
    Py_INCREF(value);
    Py_XDECREF(self->value);
    self->value = value;
    return 0;
}

/* Getter for children (read-only from Python) */
static PyObject *Cell_get_children(CellObject *self, void *closure) {
    (void)closure;
    Py_INCREF(self->children);
    return self->children;
}

static PyGetSetDef Cell_getsetters[] = {
    {"value", (getter)Cell_get_value, (setter)Cell_set_value,
     "Cell value (any Python object)", NULL},
    {"children", (getter)Cell_get_children, NULL,
     "Cell children (dict of str -> Cell)", NULL},
    {NULL}
};

/* GC traversal for cycle detection */
static int Cell_traverse(CellObject *self, visitproc visit, void *arg) {
    Py_VISIT(self->value);
    Py_VISIT(self->children);
    return 0;
}

static int Cell_clear(CellObject *self) {
    Py_CLEAR(self->value);
    Py_CLEAR(self->children);
    return 0;
}

PyTypeObject CellType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.Cell",
    .tp_doc = "A Cell in the hierarchical graph",
    .tp_basicsize = sizeof(CellObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_HAVE_GC,
    .tp_new = PyType_GenericNew,
    .tp_init = (initproc)Cell_init,
    .tp_dealloc = (destructor)Cell_dealloc,
    .tp_repr = (reprfunc)Cell_repr,
    .tp_getset = Cell_getsetters,
    .tp_traverse = (traverseproc)Cell_traverse,
    .tp_clear = (inquiry)Cell_clear,
};

int Cell_Init(PyObject *module) {
    if (PyType_Ready(&CellType) < 0)
        return -1;
    Py_INCREF(&CellType);
    if (PyModule_AddObject(module, "Cell", (PyObject *)&CellType) < 0) {
        Py_DECREF(&CellType);
        return -1;
    }
    return 0;
}

/* Create a new Cell with Void value. Returns new reference. */
PyObject *Cell_NewVoid(void) {
    CellObject *cell = PyObject_GC_New(CellObject, &CellType);
    if (!cell) return NULL;

    cell->value = get_void();
    if (!cell->value) {
        Py_DECREF(cell);
        return NULL;
    }

    cell->children = PyDict_New();
    if (!cell->children) {
        Py_DECREF(cell);
        return NULL;
    }

    PyObject_GC_Track((PyObject *)cell);
    return (PyObject *)cell;
}

/* ==================== CellRefObject ==================== */

static int CellRef_init(CellRefObject *self, PyObject *args, PyObject *kwds) {
    static char *kwlist[] = {"cell", NULL};
    PyObject *cell = NULL;

    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O", kwlist, &cell))
        return -1;

    Py_INCREF(cell);
    Py_XDECREF(self->cell_obj);
    self->cell_obj = cell;

    return 0;
}

static void CellRef_dealloc(CellRefObject *self) {
    Py_XDECREF(self->cell_obj);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CellRef_repr(CellRefObject *self) {
    return PyUnicode_FromFormat("CellRef(%p)", (void *)self->cell_obj);
}

static PyObject *CellRef_get_cell(CellRefObject *self, void *closure) {
    (void)closure;
    Py_INCREF(self->cell_obj);
    return self->cell_obj;
}

static PyGetSetDef CellRef_getsetters[] = {
    {"cell", (getter)CellRef_get_cell, NULL,
     "The Cell being referenced", NULL},
    {NULL}
};

/* GC traversal */
static int CellRef_traverse(CellRefObject *self, visitproc visit, void *arg) {
    Py_VISIT(self->cell_obj);
    return 0;
}

static int CellRef_clear(CellRefObject *self) {
    Py_CLEAR(self->cell_obj);
    return 0;
}

PyTypeObject CellRefType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.CellRef",
    .tp_doc = "Reference to a Cell",
    .tp_basicsize = sizeof(CellRefObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_HAVE_GC,
    .tp_new = PyType_GenericNew,
    .tp_init = (initproc)CellRef_init,
    .tp_dealloc = (destructor)CellRef_dealloc,
    .tp_repr = (reprfunc)CellRef_repr,
    .tp_getset = CellRef_getsetters,
    .tp_traverse = (traverseproc)CellRef_traverse,
    .tp_clear = (inquiry)CellRef_clear,
};

int CellRef_Init(PyObject *module) {
    if (PyType_Ready(&CellRefType) < 0)
        return -1;
    Py_INCREF(&CellRefType);
    if (PyModule_AddObject(module, "CellRef", (PyObject *)&CellRefType) < 0) {
        Py_DECREF(&CellRefType);
        return -1;
    }
    return 0;
}
