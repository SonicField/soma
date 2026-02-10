#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "dispatch.h"
#include "block.h"
#include "cell.h"
#include "store.h"
#include "register.h"
#include "helpers.h"
#include "isinstance_cache.h"
#include "cbuiltin.h"

/* Cached class references for isinstance checks in EXEC dispatch. */
static PyObject *cached_block_class = NULL;
static PyObject *cached_builtin_block_class = NULL;
static PyObject *cached_void_singleton_class = NULL;
static PyObject *cached_nil_singleton_class = NULL;

/* Per-call-site inline caches for isinstance checks (thread-local). */
static _Thread_local RFIsInstanceIC _block_ic = {0};
static _Thread_local RFIsInstanceIC _builtin_block_ic = {0};
static _Thread_local RFIsInstanceIC _void_exec_ic = {0};
static _Thread_local RFIsInstanceIC _nil_exec_ic = {0};

/* Lazy-init the cached classes. Returns 0 on success, -1 on error. */
static int ensure_cached_classes(void) {
    if (cached_block_class) return 0; /* already done */

    PyObject *vm = PyImport_ImportModule("soma.vm");
    if (!vm) return -1;

    cached_block_class = PyObject_GetAttrString(vm, "Block");
    if (!cached_block_class) { Py_DECREF(vm); return -1; }

    cached_builtin_block_class = PyObject_GetAttrString(vm, "BuiltinBlock");
    if (!cached_builtin_block_class) { Py_DECREF(vm); return -1; }

    cached_void_singleton_class = PyObject_GetAttrString(vm, "VoidSingleton");
    if (!cached_void_singleton_class) { Py_DECREF(vm); return -1; }

    cached_nil_singleton_class = PyObject_GetAttrString(vm, "NilSingleton");
    if (!cached_nil_singleton_class) { Py_DECREF(vm); return -1; }

    Py_DECREF(vm);
    return 0;
}

/* Fast AL pop: pops last item from Python list. Returns new reference.
 * Sets exception and returns NULL if list is empty. */
static inline PyObject *al_pop(PyObject *al) {
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size == 0) {
        return vm_error("AL underflow");
    }
    PyObject *item = PyList_GET_ITEM(al, size - 1);
    Py_INCREF(item);
    if (PyList_SetSlice(al, size - 1, size, NULL) < 0) {
        Py_DECREF(item);
        return NULL;
    }
    return item;
}

/* Helper: call storage.read_value(components) via C fast path or Python method.
 * Returns new reference to the value, or NULL on error. */
static PyObject *do_read_value(PyObject *storage, PyObject *components,
                                int is_register) {
    if (!is_register && Py_IS_TYPE(storage, &StoreType)) {
        /* Direct C fast path for Store reads — bypass Python dispatch */
        StoreObject *st = (StoreObject *)storage;
        PyObject *cell = NULL;
        int rc = store_get_cell(st->root, components, 0, &cell);
        if (rc < 0) return NULL;

        if (!cell) {
            PyObject *dot = PyUnicode_FromString(".");
            if (!dot) return NULL;
            PyObject *path_str = PyUnicode_Join(dot, components);
            Py_DECREF(dot);
            if (!path_str) return NULL;
            PyObject *result = vm_error(
                "Undefined Store path: '%U'\n"
                "  Path was never set. Did you mean to:\n"
                "    - Initialize it first: () !%U\n"
                "    - Set a nested value: <value> !%U.<child>\n"
                "    - Check a different path?\n"
                "  Hint: Auto-vivified intermediate paths can be read "
                "after writing to children.\n"
                "        Example: 42 !a.b.c creates 'a' and 'a.b' with "
                "Void, which can be read.",
                path_str, path_str, path_str);
            Py_DECREF(path_str);
            return result; /* NULL */
        }

        /* Extract value from cell */
        PyObject *value;
        if (Cell_Check(cell)) {
            value = Cell_GET_VALUE(cell);
            Py_INCREF(value);
        } else {
            value = PyObject_GetAttrString(cell, "value");
        }
        Py_DECREF(cell);
        return value;
    }

    if (is_register && Py_IS_TYPE(storage, &RegisterType)) {
        RegisterObject *reg = (RegisterObject *)storage;
        if (validate_register_path(components) < 0) return NULL;

        PyObject *cell = NULL;
        int rc = register_get_cell(reg->root, components, &cell);
        if (rc < 0) return NULL;

        if (!cell) {
            Py_ssize_t n = PyList_GET_SIZE(components);
            PyObject *path_str;
            if (n > 1) {
                PyObject *slice = PyList_GetSlice(components, 1, n);
                if (!slice) return NULL;
                PyObject *dot = PyUnicode_FromString(".");
                path_str = PyUnicode_Join(dot, slice);
                Py_DECREF(dot);
                Py_DECREF(slice);
            } else {
                path_str = PyUnicode_FromString("");
            }
            if (!path_str) return NULL;
            PyObject *result = vm_error(
                "Undefined Register path: '_.%U'\n"
                "  Register paths must be written before reading.\n"
                "  Did you forget: <value> !_.%U?",
                path_str, path_str);
            Py_DECREF(path_str);
            return result;
        }

        PyObject *value;
        if (Cell_Check(cell)) {
            value = Cell_GET_VALUE(cell);
            Py_INCREF(value);
        } else {
            value = PyObject_GetAttrString(cell, "value");
        }
        Py_DECREF(cell);
        return value;
    }

    /* Python method call for any other storage type.
     * PyObject_CallMethod manages the method reference internally — no leak. */
    return PyObject_CallMethod(storage, "read_value", "O", components);
}

/* Helper: call storage.read_ref(components) via C fast path or Python method. */
static PyObject *do_read_ref(PyObject *storage, PyObject *components,
                              int is_register) {
    if (is_register && Py_IS_TYPE(storage, &RegisterType)) {
        RegisterObject *reg = (RegisterObject *)storage;
        if (validate_register_path(components) < 0) return NULL;
        PyObject *cell = register_get_or_create_cell(reg->root, components);
        if (!cell) return NULL;
        CellRefObject *ref = PyObject_GC_New(CellRefObject, &CellRefType);
        if (!ref) { Py_DECREF(cell); return NULL; }
        ref->cell_obj = cell;  /* steals reference */
        PyObject_GC_Track((PyObject *)ref);
        return (PyObject *)ref;
    }
    return PyObject_CallMethod(storage, "read_ref", "O", components);
}

/* Helper: call storage.write_value/write_ref via C fast path or Python method. */
static int do_store(PyObject *storage, PyObject *components,
                    int is_register, int is_ref, PyObject *value) {
    /* Store.write_value C fast path */
    if (!is_register && !is_ref && Py_IS_TYPE(storage, &StoreType)) {
        StoreObject *st = (StoreObject *)storage;
        PyObject *cell = store_get_or_create_cell(st->root, components, 0);
        if (!cell) return -1;

        /* Check for CellRef write-through */
        PyObject *current_value;
        if (Cell_Check(cell)) {
            current_value = Cell_GET_VALUE(cell);
            Py_INCREF(current_value);
        } else {
            current_value = PyObject_GetAttrString(cell, "value");
            if (!current_value) { Py_DECREF(cell); return -1; }
        }

        int cur_is_cellref = is_any_cellref(current_value);
        if (cur_is_cellref < 0) {
            Py_DECREF(current_value); Py_DECREF(cell); return -1;
        }

        int val_is_cellref = is_any_cellref(value);
        if (val_is_cellref < 0) {
            Py_DECREF(current_value); Py_DECREF(cell); return -1;
        }

        if (cur_is_cellref && !val_is_cellref) {
            /* Write through CellRef */
            PyObject *target;
            if (CellRef_Check(current_value)) {
                target = CellRef_GET_CELL(current_value);
            } else {
                target = PyObject_GetAttrString(current_value, "cell");
                if (!target) {
                    Py_DECREF(current_value); Py_DECREF(cell); return -1;
                }
                Py_DECREF(target); /* borrowed */
            }
            if (Cell_Check(target)) {
                Py_INCREF(value);
                Cell_SET_VALUE(target, value);
            } else {
                if (PyObject_SetAttrString(target, "value", value) < 0) {
                    Py_DECREF(current_value); Py_DECREF(cell); return -1;
                }
            }
        } else {
            /* Normal write */
            if (Cell_Check(cell)) {
                Py_INCREF(value);
                Cell_SET_VALUE(cell, value);
            } else {
                if (PyObject_SetAttrString(cell, "value", value) < 0) {
                    Py_DECREF(current_value); Py_DECREF(cell); return -1;
                }
            }
        }

        Py_DECREF(current_value);
        Py_DECREF(cell);
        return 0;
    }

    /* Register.write_value C fast path */
    if (is_register && !is_ref && Py_IS_TYPE(storage, &RegisterType)) {
        RegisterObject *reg = (RegisterObject *)storage;
        if (validate_register_path(components) < 0) return -1;
        PyObject *cell = register_get_or_create_cell(reg->root, components);
        if (!cell) return -1;

        /* CellRef write-through (same pattern as Store) */
        PyObject *current_value;
        if (Cell_Check(cell)) {
            current_value = Cell_GET_VALUE(cell);
            Py_INCREF(current_value);
        } else {
            current_value = PyObject_GetAttrString(cell, "value");
            if (!current_value) { Py_DECREF(cell); return -1; }
        }

        int cur_is_cellref = is_any_cellref(current_value);
        if (cur_is_cellref < 0) { Py_DECREF(current_value); Py_DECREF(cell); return -1; }
        int val_is_cellref = is_any_cellref(value);
        if (val_is_cellref < 0) { Py_DECREF(current_value); Py_DECREF(cell); return -1; }

        if (cur_is_cellref && !val_is_cellref) {
            PyObject *target;
            if (CellRef_Check(current_value)) {
                target = CellRef_GET_CELL(current_value);
            } else {
                target = PyObject_GetAttrString(current_value, "cell");
                if (!target) { Py_DECREF(current_value); Py_DECREF(cell); return -1; }
                Py_DECREF(target);
            }
            if (Cell_Check(target)) {
                Py_INCREF(value);
                Cell_SET_VALUE(target, value);
            } else {
                if (PyObject_SetAttrString(target, "value", value) < 0) {
                    Py_DECREF(current_value); Py_DECREF(cell); return -1;
                }
            }
        } else {
            if (Cell_Check(cell)) {
                Py_INCREF(value);
                Cell_SET_VALUE(cell, value);
            } else {
                if (PyObject_SetAttrString(cell, "value", value) < 0) {
                    Py_DECREF(current_value); Py_DECREF(cell); return -1;
                }
            }
        }
        Py_DECREF(current_value);
        Py_DECREF(cell);
        return 0;
    }

    /* Register.write_ref C fast path */
    if (is_register && is_ref && Py_IS_TYPE(storage, &RegisterType)) {
        RegisterObject *reg = (RegisterObject *)storage;
        if (validate_register_path(components) < 0) return -1;

        int is_void = is_void_singleton(value);
        if (is_void < 0) return -1;

        if (is_void) {
            int rc = register_delete_cell(reg->root, components);
            return rc;
        }

        PyObject *cell = register_get_or_create_cell(reg->root, components);
        if (!cell) return -1;

        if (Cell_Check(cell)) {
            Py_INCREF(value);
            Cell_SET_VALUE(cell, value);
        } else {
            if (PyObject_SetAttrString(cell, "value", value) < 0) {
                Py_DECREF(cell); return -1;
            }
        }

        PyObject *children;
        if (Cell_Check(cell)) {
            children = Cell_GET_CHILDREN(cell);
        } else {
            children = PyObject_GetAttrString(cell, "children");
            if (!children) { Py_DECREF(cell); return -1; }
            Py_DECREF(children);
        }
        PyDict_Clear(children);
        Py_DECREF(cell);
        return 0;
    }

    /* Python method call for Store.write_ref and any other storage type */
    const char *method_name = is_ref ? "write_ref" : "write_value";
    PyObject *result = PyObject_CallMethod(storage, method_name,
                                            "OO", components, value);
    if (!result) return -1;
    Py_DECREF(result);
    return 0;
}


/* ==================== Main Dispatch ==================== */

int crunnode_dispatch(CRunNodeObject *node, PyObject *al,
                      PyObject *vm, PyObject *store,
                      PyObject *register_obj) {
    assert(node != NULL);
    assert(al != NULL);
    assert(vm != NULL);

    switch (node->kind) {

    case RN_PUSH_INT: {
        PyObject *val = PyLong_FromLong(node->data.int_value);
        if (!val) return -1;
        int rc = PyList_Append(al, val);
        Py_DECREF(val);
        return rc;
    }

    case RN_PUSH_STRING: {
        return PyList_Append(al, node->data.str_value);
    }

    case RN_PUSH_BLOCK: {
        return PyList_Append(al, node->data.block_obj);
    }

    case RN_READ_VALUE: {
        PyObject *storage = node->data.read.is_register ? register_obj : store;
        PyObject *value = do_read_value(storage, node->data.read.components,
                                         node->data.read.is_register);
        if (!value) return -1;
        int rc = PyList_Append(al, value);
        Py_DECREF(value);
        return rc;
    }

    case RN_READ_REF: {
        PyObject *storage = node->data.read.is_register ? register_obj : store;
        PyObject *ref = do_read_ref(storage, node->data.read.components,
                                    node->data.read.is_register);
        if (!ref) return -1;
        int rc = PyList_Append(al, ref);
        Py_DECREF(ref);
        return rc;
    }

    case RN_EXEC: {
        /* Execute target to push value onto AL */
        int rc = crunnode_dispatch(node->data.exec.target, al, vm,
                                   store, register_obj);
        if (rc < 0) return -1;

        /* Pop from AL */
        PyObject *thing = al_pop(al);
        if (!thing) return -1;

        /* Fast path: CBlock */
        if (CBlock_Check(thing)) {
            rc = CBlock_execute_internal((CBlockObject *)thing, vm, al, store);
            Py_DECREF(thing);
            return rc;
        }

        /* Fast path: CBuiltinBlock — direct C function pointer call */
        if (CBuiltinBlock_Check(thing)) {
            CBuiltinBlockObject *bb = (CBuiltinBlockObject *)thing;
            rc = bb->fn(al, vm);
            Py_DECREF(thing);
            return rc;
        }

        /* Ensure cached classes for isinstance checks */
        if (ensure_cached_classes() < 0) {
            Py_DECREF(thing);
            return -1;
        }

        /* Check Block (Python) — inline-cached isinstance */
        int is_block = rf_isinstance(thing, (PyTypeObject *)cached_block_class,
                                     &_block_ic);
        if (is_block < 0) { Py_DECREF(thing); return -1; }
        if (is_block) {
            PyObject *result = PyObject_CallMethod(thing, "execute", "O", vm);
            Py_DECREF(thing);
            if (!result) return -1;
            Py_DECREF(result);
            return 0;
        }

        /* Check BuiltinBlock — inline-cached isinstance */
        int is_builtin = rf_isinstance(thing,
                                       (PyTypeObject *)cached_builtin_block_class,
                                       &_builtin_block_ic);
        if (is_builtin < 0) { Py_DECREF(thing); return -1; }
        if (is_builtin) {
            PyObject *result = PyObject_CallMethod(thing, "execute", "O", vm);
            Py_DECREF(thing);
            if (!result) return -1;
            Py_DECREF(result);
            return 0;
        }

        /* Check VoidSingleton / NilSingleton — these are underflows
         * (inline-cached isinstance) */
        int is_void = rf_isinstance(thing,
                                    (PyTypeObject *)cached_void_singleton_class,
                                    &_void_exec_ic);
        if (is_void < 0) { Py_DECREF(thing); return -1; }
        int is_nil = rf_isinstance(thing,
                                   (PyTypeObject *)cached_nil_singleton_class,
                                   &_nil_exec_ic);
        if (is_nil < 0) { Py_DECREF(thing); return -1; }

        if (is_void || is_nil) {
            PyObject *type_name = PyObject_GetAttrString(
                (PyObject *)Py_TYPE(thing), "__name__");
            Py_DECREF(thing);
            if (!type_name) {
                vm_error("AL underflow: exec requires executable Block on AL");
                return -1;
            }
            vm_error("AL underflow: exec requires executable Block on AL, "
                     "got %U", type_name);
            Py_DECREF(type_name);
            return -1;
        }

        /* Not executable */
        PyObject *type_name = PyObject_GetAttrString(
            (PyObject *)Py_TYPE(thing), "__name__");
        Py_DECREF(thing);
        if (!type_name) {
            vm_error("Cannot execute: only Blocks are executable");
            return -1;
        }
        vm_error("Cannot execute %U: only Blocks are executable", type_name);
        Py_DECREF(type_name);
        return -1;
    }

    case RN_STORE: {
        /* Pop value from AL */
        PyObject *value = al_pop(al);
        if (!value) {
            vm_error("AL underflow: store requires value on AL");
            return -1;
        }

        PyObject *storage = node->data.store.is_register
            ? register_obj : store;

        int rc = do_store(storage, node->data.store.components,
                          node->data.store.is_register,
                          node->data.store.is_ref, value);
        Py_DECREF(value);
        return rc;
    }

    } /* end switch */

    /* Should be unreachable */
    PyErr_SetString(PyExc_SystemError, "Unknown CRunNode kind");
    return -1;
}
