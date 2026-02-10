#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "block.h"
#include "dispatch.h"
#include "helpers.h"
#include "cvmbase.h"

/* ==================== CBlock ==================== */

static void CBlock_dealloc(CBlockObject *self) {
    PyObject_GC_UnTrack(self);
    if (self->body) {
        for (Py_ssize_t i = 0; i < self->body_len; i++) {
            Py_XDECREF((PyObject *)self->body[i]);
        }
        PyMem_Free(self->body);
    }
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static int CBlock_traverse(CBlockObject *self, visitproc visit, void *arg) {
    if (self->body) {
        for (Py_ssize_t i = 0; i < self->body_len; i++) {
            Py_VISIT((PyObject *)self->body[i]);
        }
    }
    return 0;
}

static int CBlock_clear(CBlockObject *self) {
    if (self->body) {
        for (Py_ssize_t i = 0; i < self->body_len; i++) {
            Py_CLEAR(self->body[i]);
        }
    }
    return 0;
}

static PyObject *CBlock_repr(CBlockObject *self) {
    return PyUnicode_FromFormat("<CBlock body_len=%zd>", self->body_len);
}

/* Internal execute: runs the body in C, managing register save/restore.
 * al and store are borrowed references (invariant across block boundaries).
 * vm must be a CVMBase instance (asserted).
 * Returns 0 on success, -1 on error. */
int CBlock_execute_internal(CBlockObject *block, PyObject *vm,
                            PyObject *al, PyObject *store) {
    assert(block != NULL);
    assert(vm != NULL);
    assert(al != NULL);
    assert(store != NULL);
    assert(CVMBase_Check(vm));

    CVMBaseObject *cvm = (CVMBaseObject *)vm;

    /* Save register and current_block (these change per block).
     * Borrow from struct then INCREF to hold across block execution. */
    PyObject *saved_register = cvm->register_obj;
    Py_INCREF(saved_register);

    PyObject *saved_block = cvm->current_block;
    Py_INCREF(saved_block);

    /* Create fresh Register for this block */
    PyObject *new_register = PyObject_CallNoArgs((PyObject *)&RegisterType);
    if (!new_register) {
        Py_DECREF(saved_register); Py_DECREF(saved_block);
        return -1;
    }

    /* vm.register = new_register (direct struct write) */
    Py_INCREF(new_register);
    CVMBase_SET_REGISTER(vm, new_register);

    /* vm.current_block = self (direct struct write) */
    Py_INCREF((PyObject *)block);
    CVMBase_SET_CURRENT_BLOCK(vm, (PyObject *)block);

    /* Execute body nodes */
    int result = 0;
    for (Py_ssize_t i = 0; i < block->body_len; i++) {
        result = crunnode_dispatch(block->body[i], al, vm, store, new_register);
        if (result < 0) break;
    }

    /* Cleanup: restore register and current_block (try/finally semantics).
     * Direct struct writes — these cannot fail. */
    Py_INCREF(saved_register);
    CVMBase_SET_REGISTER(vm, saved_register);

    Py_INCREF(saved_block);
    CVMBase_SET_CURRENT_BLOCK(vm, saved_block);

    Py_DECREF(new_register);
    Py_DECREF(saved_register);
    Py_DECREF(saved_block);

    return result;
}

/* Python-visible execute(vm) method */
static PyObject *CBlock_execute(CBlockObject *self, PyObject *args) {
    PyObject *vm;
    if (!PyArg_ParseTuple(args, "O", &vm))
        return NULL;

    if (!CVMBase_Check(vm)) {
        PyErr_SetString(PyExc_TypeError,
            "CBlock.execute() requires a CVMBase instance");
        return NULL;
    }

    /* Read al and store directly from the struct (borrowed refs) */
    PyObject *al = CVMBase_GET_AL(vm);
    PyObject *store = CVMBase_GET_STORE(vm);

    int rc = CBlock_execute_internal(self, vm, al, store);

    if (rc < 0)
        return NULL;

    Py_RETURN_NONE;
}

static PyMethodDef CBlock_methods[] = {
    {"execute", (PyCFunction)CBlock_execute, METH_VARARGS,
     "Execute this block in the given VM context"},
    {NULL}
};

PyTypeObject CBlockType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.CBlock",
    .tp_basicsize = sizeof(CBlockObject),
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_HAVE_GC,
    .tp_dealloc = (destructor)CBlock_dealloc,
    .tp_repr = (reprfunc)CBlock_repr,
    .tp_traverse = (traverseproc)CBlock_traverse,
    .tp_clear = (inquiry)CBlock_clear,
    .tp_methods = CBlock_methods,
    .tp_doc = "C-level Block with CRunNode body array",
};

/* Factory: creates CBlock from a Python list of CRunNode objects. */
PyObject *CBlock_New(PyObject *body_list) {
    assert(body_list != NULL);
    assert(PyList_Check(body_list));

    Py_ssize_t n = PyList_GET_SIZE(body_list);

    CBlockObject *block = PyObject_GC_New(CBlockObject, &CBlockType);
    if (!block) return NULL;

    block->body_len = n;
    if (n == 0) {
        block->body = NULL;
    } else {
        block->body = PyMem_Malloc(n * sizeof(CRunNodeObject *));
        if (!block->body) {
            Py_DECREF(block);
            PyErr_NoMemory();
            return NULL;
        }
        for (Py_ssize_t i = 0; i < n; i++) {
            PyObject *item = PyList_GET_ITEM(body_list, i);
            if (!CRunNode_Check(item)) {
                /* Clean up already-assigned entries */
                for (Py_ssize_t j = 0; j < i; j++) {
                    Py_DECREF((PyObject *)block->body[j]);
                }
                PyMem_Free(block->body);
                block->body = NULL;
                block->body_len = 0;
                Py_DECREF(block);
                PyErr_SetString(PyExc_TypeError,
                    "CBlock body must contain only CRunNode objects");
                return NULL;
            }
            Py_INCREF(item);
            block->body[i] = (CRunNodeObject *)item;
        }
    }

    PyObject_GC_Track((PyObject *)block);
    return (PyObject *)block;
}

int CBlock_Init(PyObject *module) {
    if (PyType_Ready(&CBlockType) < 0)
        return -1;
    Py_INCREF(&CBlockType);
    if (PyModule_AddObject(module, "CBlock", (PyObject *)&CBlockType) < 0) {
        Py_DECREF(&CBlockType);
        return -1;
    }
    return 0;
}


/* ==================== CCompiledProgram ==================== */

static void CCompiledProgram_dealloc(CCompiledProgramObject *self) {
    PyObject_GC_UnTrack(self);
    if (self->nodes) {
        for (Py_ssize_t i = 0; i < self->node_count; i++) {
            Py_XDECREF((PyObject *)self->nodes[i]);
        }
        PyMem_Free(self->nodes);
    }
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static int CCompiledProgram_traverse(CCompiledProgramObject *self,
                                      visitproc visit, void *arg) {
    if (self->nodes) {
        for (Py_ssize_t i = 0; i < self->node_count; i++) {
            Py_VISIT((PyObject *)self->nodes[i]);
        }
    }
    return 0;
}

static int CCompiledProgram_clear(CCompiledProgramObject *self) {
    if (self->nodes) {
        for (Py_ssize_t i = 0; i < self->node_count; i++) {
            Py_CLEAR(self->nodes[i]);
        }
    }
    return 0;
}

static PyObject *CCompiledProgram_repr(CCompiledProgramObject *self) {
    return PyUnicode_FromFormat("<CCompiledProgram node_count=%zd>",
                               self->node_count);
}

/* execute(vm): iterate nodes in C, calling dispatch for each. */
static PyObject *CCompiledProgram_execute(CCompiledProgramObject *self,
                                           PyObject *args) {
    PyObject *vm;
    if (!PyArg_ParseTuple(args, "O", &vm))
        return NULL;

    if (!CVMBase_Check(vm)) {
        PyErr_SetString(PyExc_TypeError,
            "CCompiledProgram.execute() requires a CVMBase instance");
        return NULL;
    }

    /* Read VM fields directly from struct (borrowed refs) */
    PyObject *al = CVMBase_GET_AL(vm);
    PyObject *store = CVMBase_GET_STORE(vm);
    PyObject *register_obj = CVMBase_GET_REGISTER(vm);

    int result = 0;
    for (Py_ssize_t i = 0; i < self->node_count; i++) {
        result = crunnode_dispatch(self->nodes[i], al, vm, store, register_obj);
        if (result < 0) break;
    }

    if (result < 0)
        return NULL;

    Py_RETURN_NONE;
}

static PyMethodDef CCompiledProgram_methods[] = {
    {"execute", (PyCFunction)CCompiledProgram_execute, METH_VARARGS,
     "Execute all nodes in the compiled program"},
    {NULL}
};

PyTypeObject CCompiledProgramType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.CCompiledProgram",
    .tp_basicsize = sizeof(CCompiledProgramObject),
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_HAVE_GC,
    .tp_dealloc = (destructor)CCompiledProgram_dealloc,
    .tp_repr = (reprfunc)CCompiledProgram_repr,
    .tp_traverse = (traverseproc)CCompiledProgram_traverse,
    .tp_clear = (inquiry)CCompiledProgram_clear,
    .tp_methods = CCompiledProgram_methods,
    .tp_doc = "C-level compiled program (list of CRunNodes)",
};

/* Factory: creates CCompiledProgram from a Python list of CRunNode objects. */
PyObject *CCompiledProgram_New(PyObject *node_list) {
    assert(node_list != NULL);
    assert(PyList_Check(node_list));

    Py_ssize_t n = PyList_GET_SIZE(node_list);

    CCompiledProgramObject *prog = PyObject_GC_New(CCompiledProgramObject,
                                                    &CCompiledProgramType);
    if (!prog) return NULL;

    prog->node_count = n;
    if (n == 0) {
        prog->nodes = NULL;
    } else {
        prog->nodes = PyMem_Malloc(n * sizeof(CRunNodeObject *));
        if (!prog->nodes) {
            Py_DECREF(prog);
            PyErr_NoMemory();
            return NULL;
        }
        for (Py_ssize_t i = 0; i < n; i++) {
            PyObject *item = PyList_GET_ITEM(node_list, i);
            if (!CRunNode_Check(item)) {
                for (Py_ssize_t j = 0; j < i; j++) {
                    Py_DECREF((PyObject *)prog->nodes[j]);
                }
                PyMem_Free(prog->nodes);
                prog->nodes = NULL;
                prog->node_count = 0;
                Py_DECREF(prog);
                PyErr_SetString(PyExc_TypeError,
                    "CCompiledProgram nodes must contain only CRunNode objects");
                return NULL;
            }
            Py_INCREF(item);
            prog->nodes[i] = (CRunNodeObject *)item;
        }
    }

    PyObject_GC_Track((PyObject *)prog);
    return (PyObject *)prog;
}

int CCompiledProgram_Init(PyObject *module) {
    if (PyType_Ready(&CCompiledProgramType) < 0)
        return -1;
    Py_INCREF(&CCompiledProgramType);
    if (PyModule_AddObject(module, "CCompiledProgram",
                           (PyObject *)&CCompiledProgramType) < 0) {
        Py_DECREF(&CCompiledProgramType);
        return -1;
    }
    return 0;
}
