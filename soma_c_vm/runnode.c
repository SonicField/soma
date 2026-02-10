#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "runnode.h"

/* ==================== Dealloc ==================== */

static void CRunNode_dealloc(CRunNodeObject *self) {
    PyObject_GC_UnTrack(self);

    switch (self->kind) {
    case RN_PUSH_INT:
        break;
    case RN_PUSH_STRING:
        Py_XDECREF(self->data.str_value);
        break;
    case RN_PUSH_BLOCK:
        Py_XDECREF(self->data.block_obj);
        break;
    case RN_READ_VALUE:
    case RN_READ_REF:
        Py_XDECREF(self->data.read.components);
        break;
    case RN_EXEC:
        Py_XDECREF((PyObject *)self->data.exec.target);
        break;
    case RN_STORE:
        Py_XDECREF(self->data.store.components);
        break;
    }

    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* ==================== GC Traversal ==================== */

static int CRunNode_traverse(CRunNodeObject *self, visitproc visit, void *arg) {
    switch (self->kind) {
    case RN_PUSH_INT:
        break;
    case RN_PUSH_STRING:
        Py_VISIT(self->data.str_value);
        break;
    case RN_PUSH_BLOCK:
        Py_VISIT(self->data.block_obj);
        break;
    case RN_READ_VALUE:
    case RN_READ_REF:
        Py_VISIT(self->data.read.components);
        break;
    case RN_EXEC:
        Py_VISIT((PyObject *)self->data.exec.target);
        break;
    case RN_STORE:
        Py_VISIT(self->data.store.components);
        break;
    }
    return 0;
}

static int CRunNode_clear(CRunNodeObject *self) {
    switch (self->kind) {
    case RN_PUSH_INT:
        break;
    case RN_PUSH_STRING:
        Py_CLEAR(self->data.str_value);
        break;
    case RN_PUSH_BLOCK:
        Py_CLEAR(self->data.block_obj);
        break;
    case RN_READ_VALUE:
    case RN_READ_REF:
        Py_CLEAR(self->data.read.components);
        break;
    case RN_EXEC:
        Py_CLEAR(self->data.exec.target);
        break;
    case RN_STORE:
        Py_CLEAR(self->data.store.components);
        break;
    }
    return 0;
}

/* ==================== Repr ==================== */

static const char *runnode_kind_name(RunNodeKind kind) {
    switch (kind) {
    case RN_PUSH_INT:    return "PushInt";
    case RN_PUSH_STRING: return "PushString";
    case RN_PUSH_BLOCK:  return "PushBlock";
    case RN_READ_VALUE:  return "ReadValue";
    case RN_READ_REF:    return "ReadRef";
    case RN_EXEC:        return "Exec";
    case RN_STORE:       return "Store";
    }
    return "Unknown";
}

static PyObject *CRunNode_repr(CRunNodeObject *self) {
    return PyUnicode_FromFormat("CRunNode(%s)", runnode_kind_name(self->kind));
}

/* ==================== Python-visible properties ==================== */

static PyObject *CRunNode_get_kind(CRunNodeObject *self, void *closure) {
    (void)closure;
    return PyUnicode_FromString(runnode_kind_name(self->kind));
}

static PyGetSetDef CRunNode_getsetters[] = {
    {"kind", (getter)CRunNode_get_kind, NULL, "RunNode kind string", NULL},
    {NULL}
};

/* ==================== Type Definition ==================== */

PyTypeObject CRunNodeType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.CRunNode",
    .tp_basicsize = sizeof(CRunNodeObject),
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_HAVE_GC,
    .tp_dealloc = (destructor)CRunNode_dealloc,
    .tp_repr = (reprfunc)CRunNode_repr,
    .tp_traverse = (traverseproc)CRunNode_traverse,
    .tp_clear = (inquiry)CRunNode_clear,
    .tp_getset = CRunNode_getsetters,
    .tp_doc = "C-level RunNode with tagged union dispatch",
};

/* ==================== Factory Functions ==================== */

/* Allocate a new CRunNode with GC tracking. Returns new reference. */
static CRunNodeObject *crunnode_alloc(void) {
    CRunNodeObject *node = PyObject_GC_New(CRunNodeObject, &CRunNodeType);
    if (!node) return NULL;
    /* Zero the data union so all pointers start NULL */
    memset(&node->data, 0, sizeof(node->data));
    return node;
}

PyObject *CRunNode_NewPushInt(long value) {
    CRunNodeObject *node = crunnode_alloc();
    if (!node) return NULL;
    node->kind = RN_PUSH_INT;
    node->data.int_value = value;
    PyObject_GC_Track((PyObject *)node);
    return (PyObject *)node;
}

PyObject *CRunNode_NewPushString(PyObject *str_value) {
    assert(str_value != NULL);
    assert(PyUnicode_Check(str_value));
    CRunNodeObject *node = crunnode_alloc();
    if (!node) return NULL;
    node->kind = RN_PUSH_STRING;
    Py_INCREF(str_value);
    node->data.str_value = str_value;
    PyObject_GC_Track((PyObject *)node);
    return (PyObject *)node;
}

PyObject *CRunNode_NewPushBlock(PyObject *block_obj) {
    assert(block_obj != NULL);
    CRunNodeObject *node = crunnode_alloc();
    if (!node) return NULL;
    node->kind = RN_PUSH_BLOCK;
    Py_INCREF(block_obj);
    node->data.block_obj = block_obj;
    PyObject_GC_Track((PyObject *)node);
    return (PyObject *)node;
}

PyObject *CRunNode_NewReadValue(PyObject *components, int is_register) {
    assert(components != NULL);
    assert(PyList_Check(components));
    CRunNodeObject *node = crunnode_alloc();
    if (!node) return NULL;
    node->kind = RN_READ_VALUE;
    Py_INCREF(components);
    node->data.read.components = components;
    node->data.read.is_register = is_register;
    PyObject_GC_Track((PyObject *)node);
    return (PyObject *)node;
}

PyObject *CRunNode_NewReadRef(PyObject *components, int is_register) {
    assert(components != NULL);
    assert(PyList_Check(components));
    CRunNodeObject *node = crunnode_alloc();
    if (!node) return NULL;
    node->kind = RN_READ_REF;
    Py_INCREF(components);
    node->data.read.components = components;
    node->data.read.is_register = is_register;
    PyObject_GC_Track((PyObject *)node);
    return (PyObject *)node;
}

PyObject *CRunNode_NewExec(CRunNodeObject *target) {
    assert(target != NULL);
    assert(CRunNode_Check((PyObject *)target));
    CRunNodeObject *node = crunnode_alloc();
    if (!node) return NULL;
    node->kind = RN_EXEC;
    Py_INCREF(target);
    node->data.exec.target = target;
    PyObject_GC_Track((PyObject *)node);
    return (PyObject *)node;
}

PyObject *CRunNode_NewStore(PyObject *components, int is_register, int is_ref) {
    assert(components != NULL);
    assert(PyList_Check(components));
    CRunNodeObject *node = crunnode_alloc();
    if (!node) return NULL;
    node->kind = RN_STORE;
    Py_INCREF(components);
    node->data.store.components = components;
    node->data.store.is_register = is_register;
    node->data.store.is_ref = is_ref;
    PyObject_GC_Track((PyObject *)node);
    return (PyObject *)node;
}

/* ==================== Module Init ==================== */

int CRunNode_Init(PyObject *module) {
    if (PyType_Ready(&CRunNodeType) < 0)
        return -1;
    Py_INCREF(&CRunNodeType);
    if (PyModule_AddObject(module, "CRunNode", (PyObject *)&CRunNodeType) < 0) {
        Py_DECREF(&CRunNodeType);
        return -1;
    }
    return 0;
}
