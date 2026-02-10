#ifndef SOMA_C_VM_BLOCK_H
#define SOMA_C_VM_BLOCK_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "runnode.h"

/* CBlockObject: C-level Block with array of CRunNodes. */
typedef struct {
    PyObject_HEAD
    Py_ssize_t body_len;
    CRunNodeObject **body;   /* owned array of owned CRunNode pointers */
} CBlockObject;

/* CCompiledProgramObject: C-level CompiledProgram. */
typedef struct {
    PyObject_HEAD
    Py_ssize_t node_count;
    CRunNodeObject **nodes;  /* owned array of owned CRunNode pointers */
} CCompiledProgramObject;

/* Type objects */
extern PyTypeObject CBlockType;
extern PyTypeObject CCompiledProgramType;

/* Type check macros */
#define CBlock_Check(op) PyObject_TypeCheck((op), &CBlockType)
#define CCompiledProgram_Check(op) PyObject_TypeCheck((op), &CCompiledProgramType)

/* Factory functions */
PyObject *CBlock_New(PyObject *body_list);           /* list of CRunNode */
PyObject *CCompiledProgram_New(PyObject *node_list); /* list of CRunNode */

/* Internal execute — callable from C (dispatch.c). Returns 0 success, -1 error.
 * al and store are borrowed references to the VM's AL list and Store object.
 * These are invariant across block boundaries and can be cached. */
int CBlock_execute_internal(CBlockObject *block, PyObject *vm,
                            PyObject *al, PyObject *store);

/* Initialisation (call during module init) */
int CBlock_Init(PyObject *module);
int CCompiledProgram_Init(PyObject *module);

#endif /* SOMA_C_VM_BLOCK_H */
