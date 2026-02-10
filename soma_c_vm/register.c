#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "register.h"
#include "cell.h"
#include "store.h"
#include "helpers.h"

/* Interned "_" string — reused across all Register operations. */
static PyObject *str_underscore = NULL;

static PyObject *get_underscore(void) {
    if (!str_underscore) {
        str_underscore = PyUnicode_InternFromString("_");
    }
    Py_XINCREF(str_underscore);
    return str_underscore;
}

/* ==================== Path Validation ==================== */

/* Validate Register path. Returns 0 on success, -1 with exception set. */
static int validate_register_path(PyObject *components) {
    Py_ssize_t n = PyList_GET_SIZE(components);
    if (n == 0) {
        vm_error("Empty Register path not allowed");
        return -1;
    }

    PyObject *first = PyList_GET_ITEM(components, 0);
    const char *first_str = PyUnicode_AsUTF8(first);
    if (!first_str) return -1;

    if (strcmp(first_str, "_") != 0) {
        if (first_str[0] == '_') {
            /* Malformed: _root, _temp, _x etc. */
            vm_error("Invalid Register path '%s': use '_' for root or "
                     "'_.%s' for child", first_str, first_str + 1);
            return -1;
        }
        /* Build dotted path for error message */
        PyObject *dot = PyUnicode_FromString(".");
        PyObject *path_str = PyUnicode_Join(dot, components);
        Py_DECREF(dot);
        if (!path_str) return -1;
        vm_error("Register paths must start with '_', got: %U", path_str);
        Py_DECREF(path_str);
        return -1;
    }
    return 0;
}

/* ==================== Register Root Resolution ==================== */

/* Resolve the Register root and handle CellRef dereferencing.
 * Returns the children dict to start traversal from (borrowed reference),
 * or NULL (with *found_root = 0 if not found, or error if exception set).
 *
 * If auto_vivify is true, creates root if missing.
 * Sets *found_root = 1 if root was found/created, 0 if not.
 */
static PyObject *resolve_register_root(PyObject *root_dict,
                                        int auto_vivify,
                                        int *found_root) {
    PyObject *underscore = get_underscore();
    if (!underscore) return NULL;

    int contains = PyDict_Contains(root_dict, underscore);
    if (contains < 0) {
        Py_DECREF(underscore);
        return NULL;
    }

    if (!contains) {
        if (!auto_vivify) {
            *found_root = 0;
            Py_DECREF(underscore);
            return NULL;
        }
        PyObject *cell = Cell_NewVoid();
        if (!cell) {
            Py_DECREF(underscore);
            return NULL;
        }
        if (PyDict_SetItem(root_dict, underscore, cell) < 0) {
            Py_DECREF(cell);
            Py_DECREF(underscore);
            return NULL;
        }
        Py_DECREF(cell);
    }

    PyObject *root_cell = NULL;
    if (PyDict_GetItemRef(root_dict, underscore, &root_cell) < 0) {
        Py_DECREF(underscore);
        return NULL;
    }
    Py_DECREF(underscore);

    if (!root_cell) {
        *found_root = 0;
        return NULL;
    }

    *found_root = 1;

    /* Context-passing: if root's value is a CellRef, follow it */
    PyObject *val;
    if (Cell_Check(root_cell)) {
        val = Cell_GET_VALUE(root_cell);
    } else {
        val = PyObject_GetAttrString(root_cell, "value");
        if (!val) {
            Py_DECREF(root_cell);
            return NULL;
        }
        Py_DECREF(val); /* borrowed */
    }

    PyObject *actual_root;
    if (CellRef_Check(val)) {
        actual_root = CellRef_GET_CELL(val);
    } else {
        int rc = is_any_cellref(val);
        if (rc < 0) {
            Py_DECREF(root_cell);
            return NULL;
        }
        if (rc) {
            actual_root = PyObject_GetAttrString(val, "cell");
            if (!actual_root) {
                Py_DECREF(root_cell);
                return NULL;
            }
            Py_DECREF(actual_root); /* borrowed */
        } else {
            actual_root = root_cell;
        }
    }

    PyObject *children;
    if (Cell_Check(actual_root)) {
        children = Cell_GET_CHILDREN(actual_root);
    } else {
        children = PyObject_GetAttrString(actual_root, "children");
        if (!children) {
            Py_DECREF(root_cell);
            return NULL;
        }
        Py_DECREF(children); /* borrowed */
    }

    Py_DECREF(root_cell);
    return children; /* borrowed */
}

/* ==================== Register _get_cell ==================== */

/* Register-specific _get_cell that handles the _ root and CellRef at root.
 * Returns new reference to cell, or sets *out = NULL if not found.
 * Returns 0 on success, -1 on error. */
static int register_get_cell(PyObject *root_dict, PyObject *components,
                              PyObject **out) {
    Py_ssize_t n = PyList_GET_SIZE(components);
    if (n == 0) {
        *out = NULL;
        return 0;
    }

    PyObject *underscore = get_underscore();
    if (!underscore) return -1;

    /* Accessing "_" itself */
    if (n == 1) {
        PyObject *root_cell = NULL;
        if (PyDict_GetItemRef(root_dict, underscore, &root_cell) < 0) {
            Py_DECREF(underscore);
            return -1;
        }
        Py_DECREF(underscore);

        if (!root_cell) {
            *out = NULL;
            return 0;
        }

        /* Follow CellRef if root has been aliased */
        PyObject *val;
        if (Cell_Check(root_cell)) {
            val = Cell_GET_VALUE(root_cell);
        } else {
            val = PyObject_GetAttrString(root_cell, "value");
            if (!val) {
                Py_DECREF(root_cell);
                return -1;
            }
            Py_DECREF(val);
        }

        if (CellRef_Check(val)) {
            PyObject *target = CellRef_GET_CELL(val);
            Py_INCREF(target);
            Py_DECREF(root_cell);
            *out = target;
            return 0;
        }

        int rc = is_any_cellref(val);
        if (rc < 0) {
            Py_DECREF(root_cell);
            return -1;
        }
        if (rc) {
            PyObject *target = PyObject_GetAttrString(val, "cell");
            Py_DECREF(root_cell);
            if (!target) return -1;
            *out = target;
            return 0;
        }

        *out = root_cell;
        return 0;
    }

    Py_DECREF(underscore);

    /* Resolve root */
    int found_root = 0;
    PyObject *current_dict = resolve_register_root(root_dict, 0, &found_root);
    if (!found_root) {
        if (PyErr_Occurred()) return -1;
        *out = NULL;
        return 0;
    }

    /* Traverse path components[1..n-1] with CellRef dereferencing */
    for (Py_ssize_t i = 1; i < n - 1; i++) {
        PyObject *key = PyList_GET_ITEM(components, i);
        PyObject *cell = NULL;
        if (PyDict_GetItemRef(current_dict, key, &cell) < 0)
            return -1;
        if (!cell) {
            *out = NULL;
            return 0;
        }

        /* CellRef dereferencing */
        PyObject *val;
        if (Cell_Check(cell)) {
            val = Cell_GET_VALUE(cell);
        } else {
            val = PyObject_GetAttrString(cell, "value");
            if (!val) { Py_DECREF(cell); return -1; }
            Py_DECREF(val);
        }

        PyObject *actual_cell;
        if (CellRef_Check(val)) {
            actual_cell = CellRef_GET_CELL(val);
        } else {
            int rc = is_any_cellref(val);
            if (rc < 0) { Py_DECREF(cell); return -1; }
            if (rc) {
                actual_cell = PyObject_GetAttrString(val, "cell");
                if (!actual_cell) { Py_DECREF(cell); return -1; }
                Py_DECREF(actual_cell);
            } else {
                actual_cell = cell;
            }
        }

        if (Cell_Check(actual_cell)) {
            current_dict = Cell_GET_CHILDREN(actual_cell);
        } else {
            PyObject *ch = PyObject_GetAttrString(actual_cell, "children");
            Py_DECREF(cell);
            if (!ch) return -1;
            current_dict = ch;
            Py_DECREF(ch);
            goto continue_loop;
        }
        Py_DECREF(cell);
        continue_loop:;
    }

    /* Get final component */
    PyObject *final_key = PyList_GET_ITEM(components, n - 1);
    PyObject *result = NULL;
    if (PyDict_GetItemRef(current_dict, final_key, &result) < 0)
        return -1;
    *out = result;
    return 0;
}

/* ==================== Register _get_or_create_cell ==================== */

static PyObject *register_get_or_create_cell(PyObject *root_dict,
                                              PyObject *components) {
    Py_ssize_t n = PyList_GET_SIZE(components);
    if (n == 0) {
        vm_error("Cannot get cell with empty path");
        return NULL;
    }

    PyObject *underscore = get_underscore();
    if (!underscore) return NULL;

    /* Accessing "_" itself */
    if (n == 1) {
        int contains = PyDict_Contains(root_dict, underscore);
        if (contains < 0) { Py_DECREF(underscore); return NULL; }
        if (!contains) {
            PyObject *cell = Cell_NewVoid();
            if (!cell) { Py_DECREF(underscore); return NULL; }
            if (PyDict_SetItem(root_dict, underscore, cell) < 0) {
                Py_DECREF(cell);
                Py_DECREF(underscore);
                return NULL;
            }
            Py_DECREF(cell);
        }

        PyObject *root_cell = NULL;
        if (PyDict_GetItemRef(root_dict, underscore, &root_cell) < 0) {
            Py_DECREF(underscore);
            return NULL;
        }
        Py_DECREF(underscore);

        /* Follow CellRef */
        PyObject *val;
        if (Cell_Check(root_cell)) {
            val = Cell_GET_VALUE(root_cell);
        } else {
            val = PyObject_GetAttrString(root_cell, "value");
            if (!val) { Py_DECREF(root_cell); return NULL; }
            Py_DECREF(val);
        }

        if (CellRef_Check(val)) {
            PyObject *target = CellRef_GET_CELL(val);
            Py_INCREF(target);
            Py_DECREF(root_cell);
            return target;
        }
        int rc = is_any_cellref(val);
        if (rc < 0) { Py_DECREF(root_cell); return NULL; }
        if (rc) {
            PyObject *target = PyObject_GetAttrString(val, "cell");
            Py_DECREF(root_cell);
            return target;
        }

        return root_cell;
    }

    Py_DECREF(underscore);

    /* Resolve root (creates if needed) */
    int found_root = 0;
    PyObject *current_dict = resolve_register_root(root_dict, 1, &found_root);
    if (!current_dict) {
        if (PyErr_Occurred()) return NULL;
        vm_error("Failed to resolve register root");
        return NULL;
    }

    /* Auto-vivify and traverse path components[1..n-1] */
    for (Py_ssize_t i = 1; i < n - 1; i++) {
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
        }

        /* CellRef dereferencing */
        PyObject *val;
        if (Cell_Check(cell)) {
            val = Cell_GET_VALUE(cell);
        } else {
            val = PyObject_GetAttrString(cell, "value");
            if (!val) { Py_DECREF(cell); return NULL; }
            Py_DECREF(val);
        }

        PyObject *actual_cell;
        if (CellRef_Check(val)) {
            actual_cell = CellRef_GET_CELL(val);
        } else {
            int rc = is_any_cellref(val);
            if (rc < 0) { Py_DECREF(cell); return NULL; }
            if (rc) {
                actual_cell = PyObject_GetAttrString(val, "cell");
                if (!actual_cell) { Py_DECREF(cell); return NULL; }
                Py_DECREF(actual_cell);
            } else {
                actual_cell = cell;
            }
        }

        if (Cell_Check(actual_cell)) {
            current_dict = Cell_GET_CHILDREN(actual_cell);
        } else {
            PyObject *ch = PyObject_GetAttrString(actual_cell, "children");
            Py_DECREF(cell);
            if (!ch) return NULL;
            current_dict = ch;
            Py_DECREF(ch);
            continue;
        }
        Py_DECREF(cell);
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
    return result;
}

/* ==================== Register _delete_cell ==================== */

static int register_delete_cell(PyObject *root_dict, PyObject *components) {
    Py_ssize_t n = PyList_GET_SIZE(components);
    if (n == 0) return 0;

    PyObject *underscore = get_underscore();
    if (!underscore) return -1;

    if (n == 1) {
        /* Delete root "_" entirely */
        int contains = PyDict_Contains(root_dict, underscore);
        if (contains < 0) { Py_DECREF(underscore); return -1; }
        if (contains) {
            if (PyDict_DelItem(root_dict, underscore) < 0) {
                Py_DECREF(underscore);
                return -1;
            }
        }
        Py_DECREF(underscore);
        return 0;
    }

    /* Navigate to parent */
    PyObject *root_cell = NULL;
    if (PyDict_GetItemRef(root_dict, underscore, &root_cell) < 0) {
        Py_DECREF(underscore);
        return -1;
    }
    Py_DECREF(underscore);
    if (!root_cell) return 0;

    PyObject *current_dict;
    if (Cell_Check(root_cell)) {
        current_dict = Cell_GET_CHILDREN(root_cell);
    } else {
        current_dict = PyObject_GetAttrString(root_cell, "children");
        if (!current_dict) { Py_DECREF(root_cell); return -1; }
        Py_DECREF(current_dict);
    }
    Py_DECREF(root_cell);

    for (Py_ssize_t i = 1; i < n - 1; i++) {
        PyObject *key = PyList_GET_ITEM(components, i);
        PyObject *cell = NULL;
        if (PyDict_GetItemRef(current_dict, key, &cell) < 0)
            return -1;
        if (!cell) return 0;

        if (Cell_Check(cell)) {
            current_dict = Cell_GET_CHILDREN(cell);
        } else {
            PyObject *ch = PyObject_GetAttrString(cell, "children");
            Py_DECREF(cell);
            if (!ch) return -1;
            current_dict = ch;
            Py_DECREF(ch);
            continue;
        }
        Py_DECREF(cell);
    }

    PyObject *final_key = PyList_GET_ITEM(components, n - 1);
    int contains = PyDict_Contains(current_dict, final_key);
    if (contains < 0) return -1;
    if (contains) {
        if (PyDict_DelItem(current_dict, final_key) < 0)
            return -1;
    }
    return 0;
}

/* ==================== Register Methods ==================== */

static int Register_init(RegisterObject *self, PyObject *args, PyObject *kwds) {
    (void)args;
    (void)kwds;

    PyObject *root = PyDict_New();
    if (!root) return -1;

    Py_XDECREF(self->root);
    self->root = root;

    return 0;
}

static void Register_dealloc(RegisterObject *self) {
    Py_XDECREF(self->root);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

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

static PyObject *Register_read_value(RegisterObject *self, PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    if (validate_register_path(components) < 0) {
        Py_DECREF(components);
        return NULL;
    }

    PyObject *cell = NULL;
    int rc = register_get_cell(self->root, components, &cell);
    if (rc < 0) {
        Py_DECREF(components);
        return NULL;
    }

    if (!cell) {
        Py_ssize_t n = PyList_GET_SIZE(components);
        PyObject *path_str;
        if (n > 1) {
            PyObject *slice = PyList_GetSlice(components, 1, n);
            if (!slice) { Py_DECREF(components); return NULL; }
            PyObject *dot = PyUnicode_FromString(".");
            path_str = PyUnicode_Join(dot, slice);
            Py_DECREF(dot);
            Py_DECREF(slice);
        } else {
            path_str = PyUnicode_FromString("");
        }
        Py_DECREF(components);
        if (!path_str) return NULL;

        PyObject *result = vm_error(
            "Undefined Register path: '_.%U'\n"
            "  Register paths must be written before reading.\n"
            "  Did you forget: <value> !_.%U?",
            path_str, path_str);
        Py_DECREF(path_str);
        return result;
    }

    Py_DECREF(components);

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

static PyObject *Register_write_value(RegisterObject *self, PyObject *args) {
    PyObject *components_arg, *value;
    if (!PyArg_ParseTuple(args, "OO", &components_arg, &value))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    if (validate_register_path(components) < 0) {
        Py_DECREF(components);
        return NULL;
    }

    PyObject *cell = register_get_or_create_cell(self->root, components);
    Py_DECREF(components);
    if (!cell) return NULL;

    /* Check for CellRef write-through */
    PyObject *current_value;
    if (Cell_Check(cell)) {
        current_value = Cell_GET_VALUE(cell);
        Py_INCREF(current_value);
    } else {
        current_value = PyObject_GetAttrString(cell, "value");
        if (!current_value) { Py_DECREF(cell); return NULL; }
    }

    int cur_is_cellref = is_any_cellref(current_value);
    if (cur_is_cellref < 0) { Py_DECREF(current_value); Py_DECREF(cell); return NULL; }

    int val_is_cellref = is_any_cellref(value);
    if (val_is_cellref < 0) { Py_DECREF(current_value); Py_DECREF(cell); return NULL; }

    if (cur_is_cellref && !val_is_cellref) {
        PyObject *target;
        if (CellRef_Check(current_value)) {
            target = CellRef_GET_CELL(current_value);
        } else {
            target = PyObject_GetAttrString(current_value, "cell");
            if (!target) { Py_DECREF(current_value); Py_DECREF(cell); return NULL; }
            Py_DECREF(target);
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

static PyObject *Register_read_ref(RegisterObject *self, PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    if (validate_register_path(components) < 0) {
        Py_DECREF(components);
        return NULL;
    }

    PyObject *cell = register_get_or_create_cell(self->root, components);
    Py_DECREF(components);
    if (!cell) return NULL;

    CellRefObject *ref = PyObject_GC_New(CellRefObject, &CellRefType);
    if (!ref) { Py_DECREF(cell); return NULL; }
    ref->cell_obj = cell; /* steals reference */
    PyObject_GC_Track((PyObject *)ref);
    return (PyObject *)ref;
}

static PyObject *Register_write_ref(RegisterObject *self, PyObject *args) {
    PyObject *components_arg, *value;
    if (!PyArg_ParseTuple(args, "OO", &components_arg, &value))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    if (validate_register_path(components) < 0) {
        Py_DECREF(components);
        return NULL;
    }

    int is_void = is_void_singleton(value);
    if (is_void < 0) { Py_DECREF(components); return NULL; }

    if (is_void) {
        int rc = register_delete_cell(self->root, components);
        Py_DECREF(components);
        if (rc < 0) return NULL;
    } else {
        PyObject *cell = register_get_or_create_cell(self->root, components);
        Py_DECREF(components);
        if (!cell) return NULL;

        if (Cell_Check(cell)) {
            Py_INCREF(value);
            Cell_SET_VALUE(cell, value);
        } else {
            if (PyObject_SetAttrString(cell, "value", value) < 0) {
                Py_DECREF(cell);
                return NULL;
            }
        }

        PyObject *children;
        if (Cell_Check(cell)) {
            children = Cell_GET_CHILDREN(cell);
        } else {
            children = PyObject_GetAttrString(cell, "children");
            if (!children) { Py_DECREF(cell); return NULL; }
            Py_DECREF(children);
        }
        PyDict_Clear(children);
        Py_DECREF(cell);
    }

    Py_RETURN_NONE;
}

static PyObject *Register_validate_register_path_method(RegisterObject *self,
                                                         PyObject *args) {
    (void)self;
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    if (validate_register_path(components) < 0) {
        Py_DECREF(components);
        return NULL;
    }
    Py_DECREF(components);
    Py_RETURN_NONE;
}

static PyObject *Register_resolve_register_root_method(RegisterObject *self,
                                                        PyObject *args,
                                                        PyObject *kwds) {
    static char *kwlist[] = {"components", "auto_vivify", NULL};
    PyObject *components_arg;
    int auto_vivify = 0;

    if (!PyArg_ParseTupleAndKeywords(args, kwds, "O|p", kwlist,
                                      &components_arg, &auto_vivify))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    /* Validate path */
    Py_ssize_t n = PyList_GET_SIZE(components);
    if (n == 0) {
        Py_DECREF(components);
        return vm_error("Empty path not allowed");
    }
    PyObject *first = PyList_GET_ITEM(components, 0);
    const char *first_str = PyUnicode_AsUTF8(first);
    if (!first_str) { Py_DECREF(components); return NULL; }
    if (strcmp(first_str, "_") != 0) {
        Py_DECREF(components);
        return vm_error("Register paths must start with '_', got: %s", first_str);
    }

    Py_DECREF(components);

    int found_root = 0;
    PyObject *children = resolve_register_root(self->root, auto_vivify,
                                                &found_root);
    if (!found_root) {
        if (PyErr_Occurred()) return NULL;
        Py_RETURN_NONE;
    }

    Py_INCREF(children);
    return children;
}

static PyObject *Register_get_cell_method(RegisterObject *self, PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    PyObject *cell = NULL;
    int rc = register_get_cell(self->root, components, &cell);
    Py_DECREF(components);
    if (rc < 0) return NULL;
    if (!cell) Py_RETURN_NONE;
    return cell;
}

static PyObject *Register_get_or_create_cell_method(RegisterObject *self,
                                                     PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    PyObject *cell = register_get_or_create_cell(self->root, components);
    Py_DECREF(components);
    return cell;
}

static PyObject *Register_delete_cell_method(RegisterObject *self,
                                              PyObject *args) {
    PyObject *components_arg;
    if (!PyArg_ParseTuple(args, "O", &components_arg))
        return NULL;

    PyObject *components = ensure_list(components_arg);
    if (!components) return NULL;

    int rc = register_delete_cell(self->root, components);
    Py_DECREF(components);
    if (rc < 0) return NULL;
    Py_RETURN_NONE;
}

/* Getter for root */
static PyObject *Register_get_root(RegisterObject *self, void *closure) {
    (void)closure;
    Py_INCREF(self->root);
    return self->root;
}

static PyGetSetDef Register_getsetters[] = {
    {"root", (getter)Register_get_root, NULL, "Root dict", NULL},
    {NULL}
};

static PyMethodDef Register_methods[] = {
    {"read_value", (PyCFunction)Register_read_value, METH_VARARGS,
     "Read Cell value at path"},
    {"read_ref", (PyCFunction)Register_read_ref, METH_VARARGS,
     "Read CellRef at path"},
    {"write_value", (PyCFunction)Register_write_value, METH_VARARGS,
     "Write value to Cell at path"},
    {"write_ref", (PyCFunction)Register_write_ref, METH_VARARGS,
     "Replace Cell at path"},
    {"_validate_register_path",
     (PyCFunction)Register_validate_register_path_method, METH_VARARGS,
     "Validate Register path"},
    {"_resolve_register_root",
     (PyCFunction)(void(*)(void))Register_resolve_register_root_method,
     METH_VARARGS | METH_KEYWORDS,
     "Resolve Register root"},
    {"_get_cell", (PyCFunction)Register_get_cell_method, METH_VARARGS,
     "Get Cell at path without creating"},
    {"_get_or_create_cell",
     (PyCFunction)Register_get_or_create_cell_method, METH_VARARGS,
     "Get or create Cell at path"},
    {"_delete_cell", (PyCFunction)Register_delete_cell_method, METH_VARARGS,
     "Delete Cell at path"},
    {NULL}
};

PyTypeObject RegisterType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.Register",
    .tp_doc = "Block-local hierarchical Cell graph",
    .tp_basicsize = sizeof(RegisterObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT,
    .tp_new = PyType_GenericNew,
    .tp_init = (initproc)Register_init,
    .tp_dealloc = (destructor)Register_dealloc,
    .tp_methods = Register_methods,
    .tp_getset = Register_getsetters,
};

/* Direct factory — bypasses tp_call -> tp_init protocol.
 * Equivalent to RegisterType() but without the call overhead. */
PyObject *Register_New(void) {
    RegisterObject *self = (RegisterObject *)RegisterType.tp_alloc(&RegisterType, 0);
    if (!self) return NULL;
    self->root = PyDict_New();
    if (!self->root) {
        Py_DECREF(self);
        return NULL;
    }
    return (PyObject *)self;
}

int Register_Init(PyObject *module) {
    if (PyType_Ready(&RegisterType) < 0)
        return -1;
    Py_INCREF(&RegisterType);
    if (PyModule_AddObject(module, "Register", (PyObject *)&RegisterType) < 0) {
        Py_DECREF(&RegisterType);
        return -1;
    }
    return 0;
}
