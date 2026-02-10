#ifndef SOMA_C_VM_RUNNODE_H
#define SOMA_C_VM_RUNNODE_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* RunNodeKind: tag for the CRunNode dispatch union. */
typedef enum {
    RN_PUSH_INT,       /* vm.al.append(int_value) */
    RN_PUSH_STRING,    /* vm.al.append(str_value) */
    RN_PUSH_BLOCK,     /* vm.al.append(block_obj) */
    RN_READ_VALUE,     /* vm.al.append(storage.read_value(components)) */
    RN_READ_REF,       /* vm.al.append(storage.read_ref(components)) */
    RN_EXEC,           /* target.execute(vm); thing=al.pop(); dispatch */
    RN_STORE,          /* value=al.pop(); storage.write_value/ref(...) */
} RunNodeKind;

/* CRunNodeObject: tagged-union execution node, replaces Python RunNode. */
typedef struct CRunNodeStruct {
    PyObject_HEAD
    RunNodeKind kind;
    union {
        long int_value;                            /* RN_PUSH_INT */
        PyObject *str_value;                       /* RN_PUSH_STRING (owned) */
        PyObject *block_obj;                       /* RN_PUSH_BLOCK (owned) */
        struct {                                   /* RN_READ_VALUE, RN_READ_REF */
            PyObject *components;                  /*   owned ref to list[str] */
            int is_register;                       /*   1 if path[0] == "_" */
        } read;
        struct {                                   /* RN_EXEC */
            struct CRunNodeStruct *target;         /*   owned ref to sub-node */
        } exec;
        struct {                                   /* RN_STORE */
            PyObject *components;                  /*   owned ref to list[str] */
            int is_register;
            int is_ref;                            /*   1 = write_ref, 0 = write_value */
        } store;
    } data;
} CRunNodeObject;

/* Type object */
extern PyTypeObject CRunNodeType;

/* Type check macro */
#define CRunNode_Check(op) PyObject_TypeCheck((op), &CRunNodeType)

/* Factory functions — each returns a new reference or NULL on error. */
PyObject *CRunNode_NewPushInt(long value);
PyObject *CRunNode_NewPushString(PyObject *str_value);
PyObject *CRunNode_NewPushBlock(PyObject *block_obj);
PyObject *CRunNode_NewReadValue(PyObject *components, int is_register);
PyObject *CRunNode_NewReadRef(PyObject *components, int is_register);
PyObject *CRunNode_NewExec(CRunNodeObject *target);
PyObject *CRunNode_NewStore(PyObject *components, int is_register, int is_ref);

/* Initialisation (call during module init) */
int CRunNode_Init(PyObject *module);

#endif /* SOMA_C_VM_RUNNODE_H */
