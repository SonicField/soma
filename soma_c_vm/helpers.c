#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <stdarg.h>
#include "helpers.h"
#include "isinstance_cache.h"

/* Cached references to soma.vm objects */
static PyObject *cached_void = NULL;
static PyObject *cached_void_class = NULL;
static PyObject *cached_cellref_class = NULL;
static PyObject *cached_runtime_error_class = NULL;

/* Get the Void singleton from soma.vm, caching the result. */
PyObject *get_void(void) {
    if (!cached_void) {
        PyObject *vm = PyImport_ImportModule("soma.vm");
        if (!vm) return NULL;
        cached_void = PyObject_GetAttrString(vm, "Void");
        Py_DECREF(vm);
        if (!cached_void) return NULL;
    }
    Py_INCREF(cached_void);
    return cached_void;
}

/* Get the VoidSingleton class from soma.vm, caching the result. */
PyObject *get_void_class(void) {
    if (!cached_void_class) {
        PyObject *vm = PyImport_ImportModule("soma.vm");
        if (!vm) return NULL;
        cached_void_class = PyObject_GetAttrString(vm, "VoidSingleton");
        Py_DECREF(vm);
        if (!cached_void_class) return NULL;
    }
    Py_INCREF(cached_void_class);
    return cached_void_class;
}

/* Get the soma.vm.CellRef class (Python dataclass), caching the result.
 * This is needed to check isinstance for Python-created CellRefs. */
PyObject *get_cellref_class(void) {
    if (!cached_cellref_class) {
        PyObject *vm = PyImport_ImportModule("soma.vm");
        if (!vm) return NULL;
        cached_cellref_class = PyObject_GetAttrString(vm, "CellRef");
        Py_DECREF(vm);
        if (!cached_cellref_class) return NULL;
    }
    Py_INCREF(cached_cellref_class);
    return cached_cellref_class;
}

/* Raise soma.vm.RuntimeError with a formatted message string.
 * Always returns NULL for convenience: return vm_error("..."); */
PyObject *vm_error(const char *fmt, ...) {
    if (!cached_runtime_error_class) {
        PyObject *vm = PyImport_ImportModule("soma.vm");
        if (!vm) return NULL;
        cached_runtime_error_class = PyObject_GetAttrString(vm, "RuntimeError");
        Py_DECREF(vm);
        if (!cached_runtime_error_class) return NULL;
    }

    va_list ap;
    va_start(ap, fmt);
    PyObject *msg = PyUnicode_FromFormatV(fmt, ap);
    va_end(ap);
    if (!msg) return NULL;

    PyErr_SetObject(cached_runtime_error_class, msg);
    Py_DECREF(msg);
    return NULL;
}

/* Check if obj is a VoidSingleton instance. Returns 1 if true, 0 if false,
 * -1 on error. Uses MRO-identity-guarded inline cache. */
int is_void_singleton(PyObject *obj) {
    PyObject *cls = get_void_class();
    if (!cls) return -1;
    static _Thread_local RFIsInstanceIC _void_ic = {0};
    int result = rf_isinstance(obj, (PyTypeObject *)cls, &_void_ic);
    Py_DECREF(cls);
    return result;
}

/* Check if obj is a CellRef - either our C CellRef or the Python CellRef.
 * Returns 1 if true, 0 if false, -1 on error.
 * Uses MRO-identity-guarded inline cache for the Python CellRef slow path. */
int is_any_cellref(PyObject *obj) {
    /* Fast path: check our C type first (pointer compare) */
    if (CellRef_Check(obj)) return 1;

    /* Slow path: check Python CellRef class (inline-cached) */
    PyObject *cls = get_cellref_class();
    if (!cls) return -1;
    static _Thread_local RFIsInstanceIC _cellref_ic = {0};
    int result = rf_isinstance(obj, (PyTypeObject *)cls, &_cellref_ic);
    Py_DECREF(cls);
    return result;
}
