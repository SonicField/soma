#ifndef SOMA_C_ERROR_H
#define SOMA_C_ERROR_H

#define PY_SSIZE_T_CLEAN
#include <Python.h>

/* Error exception objects - defined in module.c */
extern PyObject* LexError;
extern PyObject* ParseError;

/* Raise a lex error and return NULL */
#define RAISE_LEX_ERROR(msg, line, col) do { \
    PyErr_Format(LexError, "%s at line %zd, column %zd", msg, line, col); \
    return NULL; \
} while(0)

/* Raise a parse error and return NULL */
#define RAISE_PARSE_ERROR(msg, line, col) do { \
    PyErr_Format(ParseError, "%s at line %zd, column %zd", msg, line, col); \
    return NULL; \
} while(0)

#endif /* SOMA_C_ERROR_H */
