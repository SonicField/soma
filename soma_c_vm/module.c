#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "cell.h"
#include "store.h"
#include "register.h"
#include "runnode.h"
#include "block.h"
#include "compile.h"
#include "cvmbase.h"
#include "cbuiltin.h"

/* Module method table */
static PyMethodDef soma_c_vm_methods[] = {
    {"c_compile_program", c_compile_program, METH_VARARGS,
     "Compile a list of AST statements to a CCompiledProgram"},
    {NULL, NULL, 0, NULL}
};

/* Module definition */
static struct PyModuleDef soma_c_vm_module = {
    PyModuleDef_HEAD_INIT,
    "soma_c_vm",
    "SOMA VM types (Cell, CellRef, Store, Register, CRunNode, CBlock, "
    "CCompiledProgram) implemented in C",
    -1,
    soma_c_vm_methods
};

/* Module initialisation */
PyMODINIT_FUNC PyInit_soma_c_vm(void) {
    PyObject *module = PyModule_Create(&soma_c_vm_module);
    if (!module) return NULL;

    /* Initialise Cell type */
    if (Cell_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialise CellRef type */
    if (CellRef_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialise Store type */
    if (Store_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialise Register type */
    if (Register_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialise CVMBase type (depends on Store and Register) */
    if (CVMBase_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialise CRunNode type */
    if (CRunNode_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialise CBlock type */
    if (CBlock_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialise CCompiledProgram type */
    if (CCompiledProgram_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialise CBuiltinBlock type */
    if (CBuiltinBlock_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    return module;
}
