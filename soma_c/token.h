#ifndef SOMA_C_TOKEN_H
#define SOMA_C_TOKEN_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "token_kind.h"

/* Token object structure */
typedef struct {
    PyObject_HEAD
    TokenKindValue kind;      /* Internal C enum value */
    PyObject* kind_py;        /* Cached Python TokenKind enum member */
    PyObject* value;          /* Python str (the token text) */
    Py_ssize_t line;          /* 1-based line number */
    Py_ssize_t col;           /* 1-based column number */
} TokenObject;

/* Token type object */
extern PyTypeObject TokenType;

/* Initialize Token type (call during module init) */
int Token_Init(PyObject* module);

/* Create a new Token object */
TokenObject* Token_New(TokenKindValue kind, PyObject* value,
                       Py_ssize_t line, Py_ssize_t col);

#endif /* SOMA_C_TOKEN_H */
