#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <structmember.h>
#include "cvmbase.h"
#include "store.h"
#include "register.h"

/* tp_members table: exposes struct fields as Python attributes.
 * T_OBJECT_EX means access raises AttributeError if the slot is NULL.
 * CPython 3.12+ specialises member_descriptor access to LOAD_ATTR_SLOT. */
static PyMemberDef CVMBase_members[] = {
    {"al",                T_OBJECT_EX, offsetof(CVMBaseObject, al),                0, "Accumulator List"},
    {"store",             T_OBJECT_EX, offsetof(CVMBaseObject, store),             0, "Store object"},
    {"register",          T_OBJECT_EX, offsetof(CVMBaseObject, register_obj),      0, "Register object"},
    {"current_block",     T_OBJECT_EX, offsetof(CVMBaseObject, current_block),     0, "Current block or None"},
    {"loaded_extensions", T_OBJECT_EX, offsetof(CVMBaseObject, loaded_extensions), 0, "Set of loaded extensions"},
    {NULL}
};

/* tp_init: create safe bare defaults.
 * VM.__init__ will replace store with a builtin-populated Store. */
static int CVMBase_init(CVMBaseObject *self, PyObject *args, PyObject *kwds) {
    (void)args;
    (void)kwds;

    /* al = [] */
    PyObject *al = PyList_New(0);
    if (!al) return -1;

    /* store = Store() — bare, no builtins */
    PyObject *store = PyObject_CallNoArgs((PyObject *)&StoreType);
    if (!store) { Py_DECREF(al); return -1; }

    /* register = Register() */
    PyObject *reg = PyObject_CallNoArgs((PyObject *)&RegisterType);
    if (!reg) { Py_DECREF(al); Py_DECREF(store); return -1; }

    /* current_block = None */
    PyObject *block = Py_None;
    Py_INCREF(block);

    /* loaded_extensions = set() */
    PyObject *exts = PySet_New(NULL);
    if (!exts) {
        Py_DECREF(al); Py_DECREF(store); Py_DECREF(reg); Py_DECREF(block);
        return -1;
    }

    /* Install into struct, releasing any previous values (in case __init__
     * is called more than once on the same object). */
    Py_XDECREF(self->al);
    self->al = al;

    Py_XDECREF(self->store);
    self->store = store;

    Py_XDECREF(self->register_obj);
    self->register_obj = reg;

    Py_XDECREF(self->current_block);
    self->current_block = block;

    Py_XDECREF(self->loaded_extensions);
    self->loaded_extensions = exts;

    return 0;
}

/* tp_traverse: visit all 5 owned references for GC. */
static int CVMBase_traverse(CVMBaseObject *self, visitproc visit, void *arg) {
    Py_VISIT(self->al);
    Py_VISIT(self->store);
    Py_VISIT(self->register_obj);
    Py_VISIT(self->current_block);
    Py_VISIT(self->loaded_extensions);
    return 0;
}

/* tp_clear: break reference cycles. */
static int CVMBase_clear(CVMBaseObject *self) {
    Py_CLEAR(self->al);
    Py_CLEAR(self->store);
    Py_CLEAR(self->register_obj);
    Py_CLEAR(self->current_block);
    Py_CLEAR(self->loaded_extensions);
    return 0;
}

/* tp_dealloc */
static void CVMBase_dealloc(CVMBaseObject *self) {
    PyObject_GC_UnTrack(self);
    CVMBase_clear(self);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Type object */
PyTypeObject CVMBaseType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.CVMBase",
    .tp_doc = "C base type for SOMA VM — holds VM fields as C struct members",
    .tp_basicsize = sizeof(CVMBaseObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC,
    .tp_new = PyType_GenericNew,
    .tp_init = (initproc)CVMBase_init,
    .tp_dealloc = (destructor)CVMBase_dealloc,
    .tp_traverse = (traverseproc)CVMBase_traverse,
    .tp_clear = (inquiry)CVMBase_clear,
    .tp_members = CVMBase_members,
};

int CVMBase_Init(PyObject *module) {
    if (PyType_Ready(&CVMBaseType) < 0)
        return -1;
    Py_INCREF(&CVMBaseType);
    if (PyModule_AddObject(module, "CVMBase", (PyObject *)&CVMBaseType) < 0) {
        Py_DECREF(&CVMBaseType);
        return -1;
    }
    return 0;
}
