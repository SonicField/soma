#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "store.h"
#include "cell.h"
#include "helpers.h"
#include "cbuiltin.h"

/* ==================== Traversal Helpers ==================== */

/* Follow a CellRef at any level: if the value of `cell` is a CellRef,
 * return the target cell. Otherwise return `cell` unchanged.
 * Works with both C CellRef and Python CellRef.
 * Returns a borrowed reference. Returns NULL on error. */
static PyObject *deref_cell_value(PyObject *cell) {
    PyObject *val;

    /* Fast path: C Cell type */
    if (Cell_Check(cell)) {
        val = Cell_GET_VALUE(cell);
    } else {
        val = PyObject_GetAttrString(cell, "value");
        if (!val) return NULL;
        Py_DECREF(val); /* we only need borrowed */
    }

    /* Check if val is a CellRef */
    if (CellRef_Check(val)) {
        return CellRef_GET_CELL(val);
    }

    /* Check Python CellRef */
    int rc = is_any_cellref(val);
    if (rc < 0) return NULL;
    if (rc) {
        PyObject *target = PyObject_GetAttrString(val, "cell");
        if (!target) return NULL;
        Py_DECREF(target); /* borrowed semantics */
        return target;
    }

    return cell;
}

/* Get the children dict from a cell. Returns borrowed reference. */
static PyObject *get_children(PyObject *cell) {
    if (Cell_Check(cell)) {
        return Cell_GET_CHILDREN(cell);
    }
    /* Fallback for Python Cell */
    PyObject *children = PyObject_GetAttrString(cell, "children");
    if (!children) return NULL;
    Py_DECREF(children); /* borrowed */
    return children;
}

/* Get cell at path without creating.
 * root_dict: the root dict to start traversal from
 * components: Python list of path components
 * start_idx: index to start from in components (0 for Store, 1 for Register)
 * *out: set to new reference to cell if found, NULL if not found
 * Returns 0 on success, -1 on error. */
int store_get_cell(PyObject *root_dict, PyObject *components,
                   Py_ssize_t start_idx, PyObject **out) {
    Py_ssize_t n = PyList_GET_SIZE(components);
    if (n == 0) {
        *out = NULL;
        return 0;
    }

    PyObject *current_dict = root_dict;

    /* Traverse intermediate components */
    for (Py_ssize_t i = start_idx; i < n - 1; i++) {
        PyObject *key = PyList_GET_ITEM(components, i);
        PyObject *cell = NULL;
        if (PyDict_GetItemRef(current_dict, key, &cell) < 0)
            return -1;
        if (!cell) {
            *out = NULL;
            return 0;
        }

        /* CellRef dereferencing during traversal */
        PyObject *actual_cell = deref_cell_value(cell);
        Py_DECREF(cell);
        if (!actual_cell) return -1;

        current_dict = get_children(actual_cell);
        if (!current_dict) return -1;
    }

    /* Get final component */
    PyObject *final_key = PyList_GET_ITEM(components, n - 1);
    PyObject *result = NULL;
    if (PyDict_GetItemRef(current_dict, final_key, &result) < 0)
        return -1;
    *out = result; /* new reference or NULL */
    return 0;
}

/* Get or create cell at path with auto-vivification.
 * Returns new reference to the cell, or NULL on error. */
PyObject *store_get_or_create_cell(PyObject *root_dict, PyObject *components,
                                    Py_ssize_t start_idx) {
    Py_ssize_t n = PyList_GET_SIZE(components);
    if (n == 0) {
        vm_error("Cannot get cell with empty path");
        return NULL;
    }

    PyObject *current_dict = root_dict;

    /* Auto-vivify intermediate components */
    for (Py_ssize_t i = start_idx; i < n - 1; i++) {
        PyObject *key = PyList_GET_ITEM(components, i);
        PyObject *cell = NULL;
        if (PyDict_GetItemRef(current_dict, key, &cell) < 0)
            return NULL;
        if (!cell) {
            cell = Cell_NewVoid();
            if (!cell) return NULL;
            if (PyDict_SetItem(current_dict, key, cell) < 0) {
                Py_DECREF(cell);
                return NULL;
            }
            /* cell still has our reference */
        }

        /* CellRef dereferencing during traversal */
        PyObject *actual_cell = deref_cell_value(cell);
        Py_DECREF(cell);
        if (!actual_cell) return NULL;

        current_dict = get_children(actual_cell);
        if (!current_dict) return NULL;
    }

    /* Get or create final cell */
    PyObject *final_key = PyList_GET_ITEM(components, n - 1);
    PyObject *result = NULL;
    if (PyDict_GetItemRef(current_dict, final_key, &result) < 0)
        return NULL;
    if (!result) {
        result = Cell_NewVoid();
        if (!result) return NULL;
        if (PyDict_SetItem(current_dict, final_key, result) < 0) {
            Py_DECREF(result);
            return NULL;
        }
    }
    return result; /* new reference */
}

/* Delete cell at path. Returns 0 on success, -1 on error. */
int store_delete_cell(PyObject *root_dict, PyObject *components,
                      Py_ssize_t start_idx) {
    Py_ssize_t n = PyList_GET_SIZE(components);
    if (n == 0) return 0;

    PyObject *current_dict = root_dict;

    /* Navigate to parent */
    for (Py_ssize_t i = start_idx; i < n - 1; i++) {
        PyObject *key = PyList_GET_ITEM(components, i);
        PyObject *cell = NULL;
        if (PyDict_GetItemRef(current_dict, key, &cell) < 0)
            return -1;
        if (!cell) return 0; /* path doesn't exist, nothing to delete */

        current_dict = get_children(cell);
        Py_DECREF(cell);
        if (!current_dict) return -1;
    }

    /* Delete child */
    PyObject *final_key = PyList_GET_ITEM(components, n - 1);
    int contains = PyDict_Contains(current_dict, final_key);
    if (contains < 0) return -1;
    if (contains) {
        if (PyDict_DelItem(current_dict, final_key) < 0)
            return -1;
    }
    return 0;
}

/* ==================== Store Methods ==================== */

static int Store_init(StoreObject *self, PyObject *args, PyObject *kwds) {
    (void)args;
    (void)kwds;

    PyObject *root = PyDict_New();
    if (!root) return -1;

    Py_XDECREF(self->root);
    self->root = root;

    return 0;
}

static void Store_dealloc(StoreObject *self) {
    Py_XDECREF(self->root);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

/* Convert Python list of strings to a fast-access list. Also accept tuples. */
static PyObject *ensure_list(PyObject *components) {
    if (PyList_Check(components)) {
        Py_INCREF(components);
        return components;
    }
    if (PyTuple_Check(components)) {
        return PySequence_List(components);
    }
    PyErr_SetString(PyExc_TypeError, "components must be a list or tuple");
    return NULL;
}

static PyObject *Store_read_value(StoreObject *self, PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    PyObject *cell = NULL;
    int rc = store_get_cell(self->root, components, 0, &cell);
    if (rc < 0) {
        Py_DECREF(components);
        return NULL;
    }

    if (!cell) {
        /* Build path string for error message */
        PyObject *dot = PyUnicode_FromString(".");
        PyObject *path_str = PyUnicode_Join(dot, components);
        Py_DECREF(dot);
        Py_DECREF(components);
        if (!path_str) return NULL;

        PyObject *result = vm_error(
            "Undefined Store path: '%U'\n"
            "  Path was never set. Did you mean to:\n"
            "    - Initialize it first: () !%U\n"
            "    - Set a nested value: <value> !%U.<child>\n"
            "    - Check a different path?\n"
            "  Hint: Auto-vivified intermediate paths can be read after writing to children.\n"
            "        Example: 42 !a.b.c creates 'a' and 'a.b' with Void, which can be read.",
            path_str, path_str, path_str);
        Py_DECREF(path_str);
        return result; /* NULL */
    }

    Py_DECREF(components);

    /* Get cell.value */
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

static PyObject *Store_read_ref(StoreObject *self, PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    PyObject *cell = store_get_or_create_cell(self->root, components, 0);
    Py_DECREF(components);
    if (!cell) return NULL;

    /* Create CellRef wrapping this cell */
    CellRefObject *ref = PyObject_GC_New(CellRefObject, &CellRefType);
    if (!ref) {
        Py_DECREF(cell);
        return NULL;
    }
    ref->cell_obj = cell; /* steals reference */
    PyObject_GC_Track((PyObject *)ref);
    return (PyObject *)ref;
}

static PyObject *Store_write_value(StoreObject *self, PyObject *args) {
    PyObject *components_arg, *value;
    if (!PyArg_ParseTuple(args, "OO", &components_arg, &value))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    PyObject *cell = store_get_or_create_cell(self->root, components, 0);
    Py_DECREF(components);
    if (!cell) return NULL;

    /* Get current value to check for CellRef write-through */
    PyObject *current_value;
    if (Cell_Check(cell)) {
        current_value = Cell_GET_VALUE(cell);
        Py_INCREF(current_value);
    } else {
        current_value = PyObject_GetAttrString(cell, "value");
        if (!current_value) {
            Py_DECREF(cell);
            return NULL;
        }
    }

    int cur_is_cellref = is_any_cellref(current_value);
    if (cur_is_cellref < 0) {
        Py_DECREF(current_value);
        Py_DECREF(cell);
        return NULL;
    }

    int val_is_cellref = is_any_cellref(value);
    if (val_is_cellref < 0) {
        Py_DECREF(current_value);
        Py_DECREF(cell);
        return NULL;
    }

    if (cur_is_cellref && !val_is_cellref) {
        /* Write through CellRef to target cell */
        PyObject *target;
        if (CellRef_Check(current_value)) {
            target = CellRef_GET_CELL(current_value);
        } else {
            target = PyObject_GetAttrString(current_value, "cell");
            if (!target) {
                Py_DECREF(current_value);
                Py_DECREF(cell);
                return NULL;
            }
            Py_DECREF(target); /* we use borrowed */
        }

        if (Cell_Check(target)) {
            Py_INCREF(value);
            Cell_SET_VALUE(target, value);
        } else {
            if (PyObject_SetAttrString(target, "value", value) < 0) {
                Py_DECREF(current_value);
                Py_DECREF(cell);
                return NULL;
            }
        }
    } else {
        /* Normal write */
        if (Cell_Check(cell)) {
            Py_INCREF(value);
            Cell_SET_VALUE(cell, value);
        } else {
            if (PyObject_SetAttrString(cell, "value", value) < 0) {
                Py_DECREF(current_value);
                Py_DECREF(cell);
                return NULL;
            }
        }
    }

    Py_DECREF(current_value);
    Py_DECREF(cell);
    Py_RETURN_NONE;
}

static PyObject *Store_write_ref(StoreObject *self, PyObject *args) {
    PyObject *components_arg, *value;
    if (!PyArg_ParseTuple(args, "OO", &components_arg, &value))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    int is_void = is_void_singleton(value);
    if (is_void < 0) {
        Py_DECREF(components);
        return NULL;
    }

    if (is_void) {
        /* Structural deletion */
        int rc = store_delete_cell(self->root, components, 0);
        Py_DECREF(components);
        if (rc < 0) return NULL;
    } else {
        PyObject *cell = store_get_or_create_cell(self->root, components, 0);
        Py_DECREF(components);
        if (!cell) return NULL;

        /* Set value */
        if (Cell_Check(cell)) {
            Py_INCREF(value);
            Cell_SET_VALUE(cell, value);
        } else {
            if (PyObject_SetAttrString(cell, "value", value) < 0) {
                Py_DECREF(cell);
                return NULL;
            }
        }

        /* Clear children */
        PyObject *children;
        if (Cell_Check(cell)) {
            children = Cell_GET_CHILDREN(cell);
        } else {
            children = PyObject_GetAttrString(cell, "children");
            if (!children) {
                Py_DECREF(cell);
                return NULL;
            }
            Py_DECREF(children); /* borrowed */
        }
        PyDict_Clear(children);
        Py_DECREF(cell);
    }

    Py_RETURN_NONE;
}

static PyObject *Store_populate_builtins(StoreObject *self, PyObject *args) {
    (void)args;
    /* Default implementation imports builtins from soma.vm.
     * Python subclass overrides this. The Rust version does the same. */
    PyObject *vm = PyImport_ImportModule("soma.vm");
    if (!vm) return NULL;

    PyObject *builtin_block_cls = PyObject_GetAttrString(vm, "BuiltinBlock");
    if (!builtin_block_cls) { Py_DECREF(vm); return NULL; }

    /* Macro to create a Cell with a BuiltinBlock value and insert into root */
    #define SET_BUILTIN(name, fn_name) do { \
        PyObject *fn = PyObject_GetAttrString(vm, fn_name); \
        if (!fn) goto error; \
        PyObject *bb_args = PyTuple_Pack(2, PyUnicode_FromString(name), fn); \
        Py_DECREF(fn); \
        if (!bb_args) goto error; \
        PyObject *bb = PyObject_Call(builtin_block_cls, bb_args, NULL); \
        Py_DECREF(bb_args); \
        if (!bb) goto error; \
        PyObject *cell = Cell_NewVoid(); \
        if (!cell) { Py_DECREF(bb); goto error; } \
        Py_INCREF(bb); \
        Cell_SET_VALUE(cell, bb); \
        Py_DECREF(bb); \
        PyObject *key = PyUnicode_FromString(name); \
        if (!key) { Py_DECREF(cell); goto error; } \
        PyDict_SetItem(self->root, key, cell); \
        Py_DECREF(key); \
        Py_DECREF(cell); \
    } while(0)

    #define SET_VALUE(name, attr_name) do { \
        PyObject *val = PyObject_GetAttrString(vm, attr_name); \
        if (!val) goto error; \
        PyObject *cell = Cell_NewVoid(); \
        if (!cell) { Py_DECREF(val); goto error; } \
        Py_INCREF(val); \
        Cell_SET_VALUE(cell, val); \
        Py_DECREF(val); \
        PyObject *key = PyUnicode_FromString(name); \
        if (!key) { Py_DECREF(cell); goto error; } \
        PyDict_SetItem(self->root, key, cell); \
        Py_DECREF(key); \
        Py_DECREF(cell); \
    } while(0)

    /* Core control flow */
    SET_BUILTIN("block", "builtin_block");
    SET_BUILTIN("choose", "builtin_choose");
    SET_BUILTIN("chain", "builtin_chain");

    /* Boolean constants and special values */
    SET_VALUE("True", "True_");
    SET_VALUE("False", "False_");
    SET_VALUE("Nil", "Nil");
    SET_VALUE("Void", "Void");

    /* Comparison operators */
    SET_BUILTIN("<", "builtin_lt");

    /* Arithmetic operators */
    SET_BUILTIN("+", "builtin_add");
    SET_BUILTIN("-", "builtin_subtract");
    SET_BUILTIN("*", "builtin_multiply");
    SET_BUILTIN("/", "builtin_divide");
    SET_BUILTIN("%", "builtin_modulo");

    /* I/O operations */
    SET_BUILTIN("print", "builtin_print");
    SET_BUILTIN("readLine", "builtin_read_line");

    /* Debug utilities - nested structure */
    {
        PyObject *debug_cell = Cell_NewVoid();
        if (!debug_cell) goto error;
        PyObject *debug_children = Cell_GET_CHILDREN(debug_cell);

        /* debug.al.dump */
        PyObject *al_cell = Cell_NewVoid();
        if (!al_cell) { Py_DECREF(debug_cell); goto error; }
        PyObject *al_children = Cell_GET_CHILDREN(al_cell);

        PyObject *fn = PyObject_GetAttrString(vm, "builtin_debug_al_dump");
        if (!fn) { Py_DECREF(al_cell); Py_DECREF(debug_cell); goto error; }
        PyObject *name_obj = PyUnicode_FromString("debug.al.dump");
        PyObject *bb_args = PyTuple_Pack(2, name_obj, fn);
        Py_XDECREF(name_obj);
        Py_DECREF(fn);
        if (!bb_args) { Py_DECREF(al_cell); Py_DECREF(debug_cell); goto error; }
        PyObject *bb = PyObject_Call(builtin_block_cls, bb_args, NULL);
        Py_DECREF(bb_args);
        if (!bb) { Py_DECREF(al_cell); Py_DECREF(debug_cell); goto error; }

        PyObject *dump_cell = Cell_NewVoid();
        if (!dump_cell) { Py_DECREF(bb); Py_DECREF(al_cell); Py_DECREF(debug_cell); goto error; }
        Py_INCREF(bb);
        Cell_SET_VALUE(dump_cell, bb);
        Py_DECREF(bb);

        PyObject *dump_key = PyUnicode_FromString("dump");
        PyDict_SetItem(al_children, dump_key, dump_cell);
        Py_XDECREF(dump_key);
        Py_DECREF(dump_cell);

        PyObject *al_key = PyUnicode_FromString("al");
        PyDict_SetItem(debug_children, al_key, al_cell);
        Py_XDECREF(al_key);
        Py_DECREF(al_cell);

        /* debug.chain, debug.choose, debug.error */
        const char *debug_names[] = {"chain", "choose", "error"};
        const char *debug_fns[] = {"builtin_debug_chain", "builtin_debug_choose", "builtin_debug_error"};
        const char *debug_labels[] = {"debug.chain", "debug.choose", "debug.error"};
        for (int i = 0; i < 3; i++) {
            fn = PyObject_GetAttrString(vm, debug_fns[i]);
            if (!fn) { Py_DECREF(debug_cell); goto error; }
            name_obj = PyUnicode_FromString(debug_labels[i]);
            bb_args = PyTuple_Pack(2, name_obj, fn);
            Py_XDECREF(name_obj);
            Py_DECREF(fn);
            if (!bb_args) { Py_DECREF(debug_cell); goto error; }
            bb = PyObject_Call(builtin_block_cls, bb_args, NULL);
            Py_DECREF(bb_args);
            if (!bb) { Py_DECREF(debug_cell); goto error; }

            PyObject *c = Cell_NewVoid();
            if (!c) { Py_DECREF(bb); Py_DECREF(debug_cell); goto error; }
            Py_INCREF(bb);
            Cell_SET_VALUE(c, bb);
            Py_DECREF(bb);

            PyObject *k = PyUnicode_FromString(debug_names[i]);
            PyDict_SetItem(debug_children, k, c);
            Py_XDECREF(k);
            Py_DECREF(c);
        }

        /* debug.type, debug.id */
        const char *debug_names2[] = {"type", "id"};
        const char *debug_fns2[] = {"builtin_debug_type", "builtin_debug_id"};
        const char *debug_labels2[] = {"debug.type", "debug.id"};
        for (int i = 0; i < 2; i++) {
            fn = PyObject_GetAttrString(vm, debug_fns2[i]);
            if (!fn) { Py_DECREF(debug_cell); goto error; }
            name_obj = PyUnicode_FromString(debug_labels2[i]);
            bb_args = PyTuple_Pack(2, name_obj, fn);
            Py_XDECREF(name_obj);
            Py_DECREF(fn);
            if (!bb_args) { Py_DECREF(debug_cell); goto error; }
            bb = PyObject_Call(builtin_block_cls, bb_args, NULL);
            Py_DECREF(bb_args);
            if (!bb) { Py_DECREF(debug_cell); goto error; }

            PyObject *c = Cell_NewVoid();
            if (!c) { Py_DECREF(bb); Py_DECREF(debug_cell); goto error; }
            Py_INCREF(bb);
            Cell_SET_VALUE(c, bb);
            Py_DECREF(bb);

            PyObject *k = PyUnicode_FromString(debug_names2[i]);
            PyDict_SetItem(debug_children, k, c);
            Py_XDECREF(k);
            Py_DECREF(c);
        }

        /* debug.graph.dump, debug.graph.draw */
        PyObject *graph_cell = Cell_NewVoid();
        if (!graph_cell) { Py_DECREF(debug_cell); goto error; }
        PyObject *graph_children = Cell_GET_CHILDREN(graph_cell);

        const char *graph_names[] = {"dump", "draw"};
        const char *graph_fns[] = {"builtin_debug_graph_dump", "builtin_debug_graph_draw"};
        const char *graph_labels[] = {"debug.graph.dump", "debug.graph.draw"};
        for (int i = 0; i < 2; i++) {
            fn = PyObject_GetAttrString(vm, graph_fns[i]);
            if (!fn) { Py_DECREF(graph_cell); Py_DECREF(debug_cell); goto error; }
            name_obj = PyUnicode_FromString(graph_labels[i]);
            bb_args = PyTuple_Pack(2, name_obj, fn);
            Py_XDECREF(name_obj);
            Py_DECREF(fn);
            if (!bb_args) { Py_DECREF(graph_cell); Py_DECREF(debug_cell); goto error; }
            bb = PyObject_Call(builtin_block_cls, bb_args, NULL);
            Py_DECREF(bb_args);
            if (!bb) { Py_DECREF(graph_cell); Py_DECREF(debug_cell); goto error; }

            PyObject *c = Cell_NewVoid();
            if (!c) { Py_DECREF(bb); Py_DECREF(graph_cell); Py_DECREF(debug_cell); goto error; }
            Py_INCREF(bb);
            Cell_SET_VALUE(c, bb);
            Py_DECREF(bb);

            PyObject *k = PyUnicode_FromString(graph_names[i]);
            PyDict_SetItem(graph_children, k, c);
            Py_XDECREF(k);
            Py_DECREF(c);
        }

        PyObject *graph_key = PyUnicode_FromString("graph");
        PyDict_SetItem(debug_children, graph_key, graph_cell);
        Py_XDECREF(graph_key);
        Py_DECREF(graph_cell);

        PyObject *debug_key = PyUnicode_FromString("debug");
        PyDict_SetItem(self->root, debug_key, debug_cell);
        Py_XDECREF(debug_key);
        Py_DECREF(debug_cell);
    }

    /* String operations */
    SET_BUILTIN("concat", "builtin_concat");

    /* Type conversions */
    SET_BUILTIN("toString", "builtin_to_string");
    SET_BUILTIN("toInt", "builtin_to_int");

    /* Type predicates */
    SET_BUILTIN("isVoid", "builtin_is_void");
    SET_BUILTIN("isNil", "builtin_is_nil");

    /* Extension system */
    SET_BUILTIN("use", "builtin_use");

    #undef SET_BUILTIN
    #undef SET_VALUE

    /* Replace ported builtins with C versions */
    if (CBuiltinBlock_populate(self->root) < 0) goto error;

    Py_DECREF(builtin_block_cls);
    Py_DECREF(vm);
    Py_RETURN_NONE;

error:
    Py_XDECREF(builtin_block_cls);
    Py_XDECREF(vm);
    return NULL;
}

static PyObject *Store_get_cell_method(StoreObject *self, PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    PyObject *cell = NULL;
    int rc = store_get_cell(self->root, components, 0, &cell);
    Py_DECREF(components);
    if (rc < 0) return NULL;
    if (!cell) Py_RETURN_NONE;
    return cell;
}

static PyObject *Store_get_or_create_cell_method(StoreObject *self, PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    PyObject *cell = store_get_or_create_cell(self->root, components, 0);
    Py_DECREF(components);
    return cell;
}

/* Getter for root */
static PyObject *Store_get_root(StoreObject *self, void *closure) {
    (void)closure;
    Py_INCREF(self->root);
    return self->root;
}

static PyGetSetDef Store_getsetters[] = {
    {"root", (getter)Store_get_root, NULL, "Root dict", NULL},
    {NULL}
};

static PyMethodDef Store_methods[] = {
    {"read_value", (PyCFunction)Store_read_value, METH_VARARGS,
     "Read Cell value at path"},
    {"read_ref", (PyCFunction)Store_read_ref, METH_VARARGS,
     "Read CellRef at path"},
    {"write_value", (PyCFunction)Store_write_value, METH_VARARGS,
     "Write value to Cell at path"},
    {"write_ref", (PyCFunction)Store_write_ref, METH_VARARGS,
     "Replace Cell at path"},
    {"_populate_builtins", (PyCFunction)Store_populate_builtins, METH_NOARGS,
     "Populate Store with builtins"},
    {"_get_cell", (PyCFunction)Store_get_cell_method, METH_VARARGS,
     "Get Cell at path without creating"},
    {"_get_or_create_cell", (PyCFunction)Store_get_or_create_cell_method, METH_VARARGS,
     "Get or create Cell at path"},
    {NULL}
};

PyTypeObject StoreType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.Store",
    .tp_doc = "Global hierarchical Cell graph",
    .tp_basicsize = sizeof(StoreObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE,
    .tp_new = PyType_GenericNew,
    .tp_init = (initproc)Store_init,
    .tp_dealloc = (destructor)Store_dealloc,
    .tp_methods = Store_methods,
    .tp_getset = Store_getsetters,
};

int Store_Init(PyObject *module) {
    if (PyType_Ready(&StoreType) < 0)
        return -1;
    Py_INCREF(&StoreType);
    if (PyModule_AddObject(module, "Store", (PyObject *)&StoreType) < 0) {
        Py_DECREF(&StoreType);
        return -1;
    }
    return 0;
}
