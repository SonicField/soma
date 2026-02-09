#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "token_kind.h"

/* Global Python TokenKind enum type */
PyObject* TokenKindEnum = NULL;

/* Cached enum members */
PyObject* TokenKindValues[8] = {NULL};

/* Token kind names */
static const char* token_kind_names[] = {
    "INT",
    "PATH",
    "EXEC",
    "STORE",
    "LBRACE",
    "RBRACE",
    "STRING",
    "EOF",
};

int TokenKind_Init(PyObject* module) {
    /* Import enum module */
    PyObject* enum_module = PyImport_ImportModule("enum");
    if (!enum_module) return -1;

    /* Get IntEnum class */
    PyObject* int_enum = PyObject_GetAttrString(enum_module, "IntEnum");
    Py_DECREF(enum_module);
    if (!int_enum) return -1;

    /* Build members dict */
    PyObject* members = PyDict_New();
    if (!members) {
        Py_DECREF(int_enum);
        return -1;
    }

    for (int i = 0; i < 8; i++) {
        PyObject* value = PyLong_FromLong(i);
        PyDict_SetItemString(members, token_kind_names[i], value);
        Py_DECREF(value);
    }

    /* Create TokenKind enum: IntEnum("TokenKind", members) */
    PyObject* args = Py_BuildValue("(sO)", "TokenKind", members);
    Py_DECREF(members);
    if (!args) {
        Py_DECREF(int_enum);
        return -1;
    }

    TokenKindEnum = PyObject_Call(int_enum, args, NULL);
    Py_DECREF(int_enum);
    Py_DECREF(args);
    if (!TokenKindEnum) return -1;

    /* Cache enum members */
    for (int i = 0; i < 8; i++) {
        TokenKindValues[i] = PyObject_GetAttrString(TokenKindEnum, token_kind_names[i]);
        if (!TokenKindValues[i]) {
            Py_DECREF(TokenKindEnum);
            TokenKindEnum = NULL;
            return -1;
        }
    }

    /* Add TokenKind to module */
    if (PyModule_AddObject(module, "TokenKind", TokenKindEnum) < 0) {
        Py_DECREF(TokenKindEnum);
        TokenKindEnum = NULL;
        return -1;
    }

    return 0;
}

PyObject* TokenKind_Get(TokenKindValue kind) {
    if (kind < 0 || kind >= 8) {
        PyErr_SetString(PyExc_ValueError, "Invalid TokenKind value");
        return NULL;
    }
    Py_INCREF(TokenKindValues[kind]);
    return TokenKindValues[kind];
}
