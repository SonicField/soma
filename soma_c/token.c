#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <structmember.h>
#include <stddef.h>
#include "token.h"
#include "token_kind.h"

/* Token deallocation */
static void Token_dealloc(TokenObject* self) {
    Py_XDECREF(self->kind_py);
    Py_XDECREF(self->value);
    Py_TYPE(self)->tp_free((PyObject*)self);
}

/* Token __repr__ */
static PyObject* Token_repr(TokenObject* self) {
    PyObject* kind_name = PyObject_GetAttrString(self->kind_py, "name");
    if (!kind_name) return NULL;

    PyObject* result = PyUnicode_FromFormat(
        "Token(%U, %R, line=%zd, col=%zd)",
        kind_name, self->value, self->line, self->col
    );
    Py_DECREF(kind_name);
    return result;
}

/* Token members (read-only attributes) */
static PyMemberDef Token_members[] = {
    {"line", T_PYSSIZET, offsetof(TokenObject, line), READONLY, "Line number (1-based)"},
    {"col", T_PYSSIZET, offsetof(TokenObject, col), READONLY, "Column number (1-based)"},
    {NULL}
};

/* Token getters */
static PyObject* Token_get_kind(TokenObject* self, void* closure) {
    (void)closure;
    Py_INCREF(self->kind_py);
    return self->kind_py;
}

static PyObject* Token_get_value(TokenObject* self, void* closure) {
    (void)closure;
    Py_INCREF(self->value);
    return self->value;
}

static PyGetSetDef Token_getsetters[] = {
    {"kind", (getter)Token_get_kind, NULL, "Token kind (TokenKind enum member)", NULL},
    {"value", (getter)Token_get_value, NULL, "Token value (string)", NULL},
    {NULL}
};

/* Token type definition */
PyTypeObject TokenType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c.Token",
    .tp_doc = "Token object representing a lexical token",
    .tp_basicsize = sizeof(TokenObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT,
    .tp_dealloc = (destructor)Token_dealloc,
    .tp_repr = (reprfunc)Token_repr,
    .tp_members = Token_members,
    .tp_getset = Token_getsetters,
};

int Token_Init(PyObject* module) {
    if (PyType_Ready(&TokenType) < 0)
        return -1;

    Py_INCREF(&TokenType);
    if (PyModule_AddObject(module, "Token", (PyObject*)&TokenType) < 0) {
        Py_DECREF(&TokenType);
        return -1;
    }

    return 0;
}

TokenObject* Token_New(TokenKindValue kind, PyObject* value,
                       Py_ssize_t line, Py_ssize_t col) {
    TokenObject* token = PyObject_New(TokenObject, &TokenType);
    if (!token) return NULL;

    token->kind = kind;
    token->kind_py = TokenKind_Get(kind);
    if (!token->kind_py) {
        Py_DECREF(token);
        return NULL;
    }

    Py_INCREF(value);
    token->value = value;
    token->line = line;
    token->col = col;

    return token;
}
