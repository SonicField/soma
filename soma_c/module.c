#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "lexer.h"
#include "parser.h"
#include "token.h"
#include "token_kind.h"

/* Error exception objects */
PyObject* LexError = NULL;
PyObject* ParseError = NULL;

/* Module method table */
static PyMethodDef soma_c_methods[] = {
    {"lex", soma_c_lex, METH_VARARGS, "Lex source code into a list of tokens"},
    {"parse", soma_c_parse, METH_VARARGS, "Parse source code into an AST dict"},
    {NULL, NULL, 0, NULL}
};

/* Module definition */
static struct PyModuleDef soma_c_module = {
    PyModuleDef_HEAD_INIT,
    "soma_c",
    "SOMA language lexer and parser (C implementation)",
    -1,
    soma_c_methods
};

/* Module initialization */
PyMODINIT_FUNC PyInit_soma_c(void) {
    PyObject* module = PyModule_Create(&soma_c_module);
    if (!module) return NULL;

    /* Initialize TokenKind enum */
    if (TokenKind_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Initialize Token type */
    if (Token_Init(module) < 0) {
        Py_DECREF(module);
        return NULL;
    }

    /* Create LexError exception */
    LexError = PyErr_NewException("soma_c.LexError", PyExc_Exception, NULL);
    if (!LexError) {
        Py_DECREF(module);
        return NULL;
    }
    Py_INCREF(LexError);
    if (PyModule_AddObject(module, "LexError", LexError) < 0) {
        Py_DECREF(LexError);
        Py_DECREF(module);
        return NULL;
    }

    /* Create ParseError exception */
    ParseError = PyErr_NewException("soma_c.ParseError", PyExc_Exception, NULL);
    if (!ParseError) {
        Py_DECREF(module);
        return NULL;
    }
    Py_INCREF(ParseError);
    if (PyModule_AddObject(module, "ParseError", ParseError) < 0) {
        Py_DECREF(ParseError);
        Py_DECREF(module);
        return NULL;
    }

    return module;
}
