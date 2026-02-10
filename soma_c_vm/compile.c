#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "compile.h"
#include "runnode.h"
#include "block.h"

/* Cached AST node classes from soma.parser */
static PyObject *cls_IntNode = NULL;
static PyObject *cls_StringNode = NULL;
static PyObject *cls_BlockNode = NULL;
static PyObject *cls_ValuePath = NULL;
static PyObject *cls_ReferencePath = NULL;
static PyObject *cls_ExecNode = NULL;
static PyObject *cls_StoreNode = NULL;

/* Cached soma.vm.CompileError */
static PyObject *cls_CompileError = NULL;

/* Lazy-init the cached AST classes. Returns 0 on success, -1 on error. */
static int ensure_ast_classes(void) {
    if (cls_IntNode) return 0; /* already done */

    PyObject *parser = PyImport_ImportModule("soma.parser");
    if (!parser) return -1;

    cls_IntNode = PyObject_GetAttrString(parser, "IntNode");
    cls_StringNode = PyObject_GetAttrString(parser, "StringNode");
    cls_BlockNode = PyObject_GetAttrString(parser, "BlockNode");
    cls_ValuePath = PyObject_GetAttrString(parser, "ValuePath");
    cls_ReferencePath = PyObject_GetAttrString(parser, "ReferencePath");
    cls_ExecNode = PyObject_GetAttrString(parser, "ExecNode");
    cls_StoreNode = PyObject_GetAttrString(parser, "StoreNode");
    Py_DECREF(parser);

    if (!cls_IntNode || !cls_StringNode || !cls_BlockNode ||
        !cls_ValuePath || !cls_ReferencePath || !cls_ExecNode ||
        !cls_StoreNode) {
        return -1;
    }

    PyObject *vm = PyImport_ImportModule("soma.vm");
    if (!vm) return -1;
    cls_CompileError = PyObject_GetAttrString(vm, "CompileError");
    Py_DECREF(vm);
    if (!cls_CompileError) return -1;

    return 0;
}

/* Helper: raise CompileError with formatted message. Returns NULL. */
static PyObject *compile_error(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    PyObject *msg = PyUnicode_FromFormatV(fmt, ap);
    va_end(ap);
    if (!msg) return NULL;

    if (cls_CompileError) {
        PyErr_SetObject(cls_CompileError, msg);
    } else {
        PyErr_SetObject(PyExc_RuntimeError, msg);
    }
    Py_DECREF(msg);
    return NULL;
}

/* Compile a single AST node to a CRunNode. */
PyObject *c_compile_node(PyObject *node) {
    if (ensure_ast_classes() < 0)
        return NULL;

    int rc;

    /* IntNode */
    rc = PyObject_IsInstance(node, cls_IntNode);
    if (rc < 0) return NULL;
    if (rc) {
        PyObject *val_obj = PyObject_GetAttrString(node, "value");
        if (!val_obj) return NULL;
        long val = PyLong_AsLong(val_obj);
        Py_DECREF(val_obj);
        if (val == -1 && PyErr_Occurred()) return NULL;
        return CRunNode_NewPushInt(val);
    }

    /* StringNode */
    rc = PyObject_IsInstance(node, cls_StringNode);
    if (rc < 0) return NULL;
    if (rc) {
        PyObject *val = PyObject_GetAttrString(node, "value");
        if (!val) return NULL;
        PyObject *result = CRunNode_NewPushString(val);
        Py_DECREF(val);
        return result;
    }

    /* BlockNode */
    rc = PyObject_IsInstance(node, cls_BlockNode);
    if (rc < 0) return NULL;
    if (rc) {
        PyObject *body = PyObject_GetAttrString(node, "body");
        if (!body) return NULL;

        Py_ssize_t n = PyList_GET_SIZE(body);
        PyObject *compiled_body = PyList_New(n);
        if (!compiled_body) { Py_DECREF(body); return NULL; }

        for (Py_ssize_t i = 0; i < n; i++) {
            PyObject *child = PyList_GET_ITEM(body, i);
            PyObject *compiled = c_compile_node(child);
            if (!compiled) {
                Py_DECREF(compiled_body);
                Py_DECREF(body);
                return NULL;
            }
            PyList_SET_ITEM(compiled_body, i, compiled); /* steals ref */
        }
        Py_DECREF(body);

        /* Create CBlock from compiled body */
        PyObject *block = CBlock_New(compiled_body);
        Py_DECREF(compiled_body);
        if (!block) return NULL;

        /* Return a PushBlock node that will push this CBlock onto AL */
        PyObject *result = CRunNode_NewPushBlock(block);
        Py_DECREF(block);
        return result;
    }

    /* ValuePath */
    rc = PyObject_IsInstance(node, cls_ValuePath);
    if (rc < 0) return NULL;
    if (rc) {
        PyObject *components = PyObject_GetAttrString(node, "components");
        if (!components) return NULL;

        /* Ensure it's a list */
        if (!PyList_Check(components)) {
            PyObject *as_list = PySequence_List(components);
            Py_DECREF(components);
            if (!as_list) return NULL;
            components = as_list;
        }

        Py_ssize_t n = PyList_GET_SIZE(components);
        int is_register = 0;
        if (n > 0) {
            PyObject *first = PyList_GET_ITEM(components, 0);
            const char *s = PyUnicode_AsUTF8(first);
            if (!s) { Py_DECREF(components); return NULL; }
            is_register = (strcmp(s, "_") == 0);
        }

        PyObject *result = CRunNode_NewReadValue(components, is_register);
        Py_DECREF(components);
        return result;
    }

    /* ReferencePath */
    rc = PyObject_IsInstance(node, cls_ReferencePath);
    if (rc < 0) return NULL;
    if (rc) {
        PyObject *components = PyObject_GetAttrString(node, "components");
        if (!components) return NULL;

        if (!PyList_Check(components)) {
            PyObject *as_list = PySequence_List(components);
            Py_DECREF(components);
            if (!as_list) return NULL;
            components = as_list;
        }

        Py_ssize_t n = PyList_GET_SIZE(components);
        int is_register = 0;
        if (n > 0) {
            PyObject *first = PyList_GET_ITEM(components, 0);
            const char *s = PyUnicode_AsUTF8(first);
            if (!s) { Py_DECREF(components); return NULL; }
            is_register = (strcmp(s, "_") == 0);
        }

        PyObject *result = CRunNode_NewReadRef(components, is_register);
        Py_DECREF(components);
        return result;
    }

    /* ExecNode */
    rc = PyObject_IsInstance(node, cls_ExecNode);
    if (rc < 0) return NULL;
    if (rc) {
        PyObject *target = PyObject_GetAttrString(node, "target");
        if (!target) return NULL;

        PyObject *compiled_target = c_compile_node(target);
        Py_DECREF(target);
        if (!compiled_target) return NULL;

        PyObject *result = CRunNode_NewExec((CRunNodeObject *)compiled_target);
        Py_DECREF(compiled_target);
        return result;
    }

    /* StoreNode */
    rc = PyObject_IsInstance(node, cls_StoreNode);
    if (rc < 0) return NULL;
    if (rc) {
        PyObject *target = PyObject_GetAttrString(node, "target");
        if (!target) return NULL;

        /* Check if target is ReferencePath (is_ref) */
        int is_ref = PyObject_IsInstance(target, cls_ReferencePath);
        if (is_ref < 0) { Py_DECREF(target); return NULL; }

        PyObject *components = PyObject_GetAttrString(target, "components");
        Py_DECREF(target);
        if (!components) return NULL;

        if (!PyList_Check(components)) {
            PyObject *as_list = PySequence_List(components);
            Py_DECREF(components);
            if (!as_list) return NULL;
            components = as_list;
        }

        Py_ssize_t n = PyList_GET_SIZE(components);
        int is_register = 0;
        if (n > 0) {
            PyObject *first = PyList_GET_ITEM(components, 0);
            const char *s = PyUnicode_AsUTF8(first);
            if (!s) { Py_DECREF(components); return NULL; }
            is_register = (strcmp(s, "_") == 0);
        }

        PyObject *result = CRunNode_NewStore(components, is_register, is_ref);
        Py_DECREF(components);
        return result;
    }

    /* Unknown node type */
    PyObject *type_name = PyObject_GetAttrString(
        (PyObject *)Py_TYPE(node), "__name__");
    if (type_name) {
        compile_error("Unknown AST node type: %U", type_name);
        Py_DECREF(type_name);
    } else {
        compile_error("Unknown AST node type");
    }
    return NULL;
}

/* Module-level function: c_compile_program(statements)
 * Takes a Python list of AST statement nodes.
 * Returns CCompiledProgram. */
PyObject *c_compile_program(PyObject *self, PyObject *args) {
    (void)self;
    PyObject *statements;
    if (!PyArg_ParseTuple(args, "O", &statements))
        return NULL;

    if (!PyList_Check(statements)) {
        PyErr_SetString(PyExc_TypeError,
            "c_compile_program expects a list of AST statements");
        return NULL;
    }

    Py_ssize_t n = PyList_GET_SIZE(statements);
    PyObject *compiled = PyList_New(n);
    if (!compiled) return NULL;

    for (Py_ssize_t i = 0; i < n; i++) {
        PyObject *stmt = PyList_GET_ITEM(statements, i);
        PyObject *node = c_compile_node(stmt);
        if (!node) {
            Py_DECREF(compiled);
            return NULL;
        }
        PyList_SET_ITEM(compiled, i, node); /* steals ref */
    }

    PyObject *result = CCompiledProgram_New(compiled);
    Py_DECREF(compiled);
    return result;
}
