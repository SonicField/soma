#ifndef SOMA_C_TOKEN_KIND_H
#define SOMA_C_TOKEN_KIND_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* TokenKind enum values */
typedef enum {
    TOKEN_INT = 0,
    TOKEN_PATH = 1,
    TOKEN_EXEC = 2,
    TOKEN_STORE = 3,
    TOKEN_LBRACE = 4,
    TOKEN_RBRACE = 5,
    TOKEN_STRING = 6,
    TOKEN_EOF = 7,
} TokenKindValue;

/* Python TokenKind enum type */
extern PyObject* TokenKindEnum;

/* Cached enum members for fast access */
extern PyObject* TokenKindValues[8];

/* Initialize the TokenKind enum (call during module init) */
int TokenKind_Init(PyObject* module);

/* Get the Python enum member for a TokenKindValue */
PyObject* TokenKind_Get(TokenKindValue kind);

#endif /* SOMA_C_TOKEN_KIND_H */
