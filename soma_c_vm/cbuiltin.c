#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "cbuiltin.h"
#include "cell.h"
#include "helpers.h"
#include "cvmbase.h"
#include "block.h"
#include "isinstance_cache.h"

/* ==================== CBuiltinBlock Type ==================== */

static void CBuiltinBlock_dealloc(CBuiltinBlockObject *self) {
    Py_XDECREF(self->name);
    Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *CBuiltinBlock_repr(CBuiltinBlockObject *self) {
    return PyUnicode_FromFormat("<CBuiltinBlock '%U'>", self->name);
}

/* Python-callable execute(vm) method for compatibility */
static PyObject *CBuiltinBlock_execute(CBuiltinBlockObject *self, PyObject *args) {
    PyObject *vm;
    if (!PyArg_ParseTuple(args, "O", &vm))
        return NULL;

    PyObject *al = CVMBase_GET_AL(vm);
    int rc = self->fn(al, vm);
    if (rc < 0) return NULL;
    Py_RETURN_NONE;
}

static PyMethodDef CBuiltinBlock_methods[] = {
    {"execute", (PyCFunction)CBuiltinBlock_execute, METH_VARARGS,
     "Execute this builtin"},
    {NULL}
};

PyTypeObject CBuiltinBlockType = {
    PyVarObject_HEAD_INIT(NULL, 0)
    .tp_name = "soma_c_vm.CBuiltinBlock",
    .tp_doc = "C builtin block with direct function pointer dispatch",
    .tp_basicsize = sizeof(CBuiltinBlockObject),
    .tp_itemsize = 0,
    .tp_flags = Py_TPFLAGS_DEFAULT,
    .tp_dealloc = (destructor)CBuiltinBlock_dealloc,
    .tp_repr = (reprfunc)CBuiltinBlock_repr,
    .tp_methods = CBuiltinBlock_methods,
};

PyObject *CBuiltinBlock_New(const char *name, CBuiltinFn fn) {
    CBuiltinBlockObject *self = PyObject_New(CBuiltinBlockObject, &CBuiltinBlockType);
    if (!self) return NULL;
    self->name = PyUnicode_FromString(name);
    if (!self->name) {
        Py_DECREF(self);
        return NULL;
    }
    self->fn = fn;
    return (PyObject *)self;
}

int CBuiltinBlock_Init(PyObject *module) {
    if (PyType_Ready(&CBuiltinBlockType) < 0)
        return -1;
    Py_INCREF(&CBuiltinBlockType);
    if (PyModule_AddObject(module, "CBuiltinBlock",
                           (PyObject *)&CBuiltinBlockType) < 0) {
        Py_DECREF(&CBuiltinBlockType);
        return -1;
    }
    return 0;
}

/* ==================== AL Helper ==================== */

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

/* ==================== Cached Singletons ==================== */

static PyTypeObject *cached_nil_type = NULL;
static PyTypeObject *cached_void_type = NULL;
static PyTypeObject *cached_false_type = NULL;
static PyObject *cached_true_val = NULL;
static PyObject *cached_false_val = NULL;
static PyObject *cached_nil_val = NULL;

/* Cached Python Block/BuiltinBlock classes for chain's isinstance fallback */
static PyObject *cached_block_class = NULL;
static PyObject *cached_builtin_block_class = NULL;

/* Per-call-site inline caches for chain's isinstance checks */
static _Thread_local RFIsInstanceIC _chain_block_ic = {0};
static _Thread_local RFIsInstanceIC _chain_builtin_ic = {0};

static int ensure_cached_singletons(void) {
    if (cached_nil_type) return 0;
    PyObject *vm_mod = PyImport_ImportModule("soma.vm");
    if (!vm_mod) return -1;

    cached_nil_type = (PyTypeObject *)PyObject_GetAttrString(vm_mod, "NilSingleton");
    cached_void_type = (PyTypeObject *)PyObject_GetAttrString(vm_mod, "VoidSingleton");
    cached_false_type = (PyTypeObject *)PyObject_GetAttrString(vm_mod, "FalseSingleton");
    cached_true_val = PyObject_GetAttrString(vm_mod, "True_");
    cached_false_val = PyObject_GetAttrString(vm_mod, "False_");
    cached_nil_val = PyObject_GetAttrString(vm_mod, "Nil");
    cached_block_class = PyObject_GetAttrString(vm_mod, "Block");
    cached_builtin_block_class = PyObject_GetAttrString(vm_mod, "BuiltinBlock");

    Py_DECREF(vm_mod);

    if (!cached_nil_type || !cached_void_type || !cached_false_type ||
        !cached_true_val || !cached_false_val || !cached_nil_val ||
        !cached_block_class || !cached_builtin_block_class) {
        return -1;
    }
    return 0;
}

/* ==================== C Builtin Implementations ==================== */

static int c_builtin_choose(PyObject *al, PyObject *vm) {
    (void)vm;
    if (ensure_cached_singletons() < 0) return -1;
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size < 3) { vm_error("AL underflow: >choose requires 3 values"); return -1; }

    PyObject *false_val = al_pop(al);
    PyObject *true_val = al_pop(al);
    PyObject *condition = al_pop(al);
    if (!false_val || !true_val || !condition) {
        Py_XDECREF(false_val); Py_XDECREF(true_val); Py_XDECREF(condition);
        return -1;
    }

    /* Truthiness: only Nil, Void, False_ are falsy */
    int is_true = !Py_IS_TYPE(condition, cached_nil_type) &&
                  !Py_IS_TYPE(condition, cached_void_type) &&
                  !Py_IS_TYPE(condition, cached_false_type);

    PyObject *selected = is_true ? true_val : false_val;
    int rc = PyList_Append(al, selected);
    Py_DECREF(false_val); Py_DECREF(true_val); Py_DECREF(condition);
    return rc;
}

static int c_builtin_is_nil(PyObject *al, PyObject *vm) {
    (void)vm;
    if (ensure_cached_singletons() < 0) return -1;
    PyObject *value = al_pop(al);
    if (!value) return -1;

    PyObject *result = Py_IS_TYPE(value, cached_nil_type) ? cached_true_val : cached_false_val;
    Py_DECREF(value);
    return PyList_Append(al, result);
}

static int c_builtin_is_void(PyObject *al, PyObject *vm) {
    (void)vm;
    if (ensure_cached_singletons() < 0) return -1;
    PyObject *value = al_pop(al);
    if (!value) return -1;

    PyObject *result = Py_IS_TYPE(value, cached_void_type) ? cached_true_val : cached_false_val;
    Py_DECREF(value);
    return PyList_Append(al, result);
}

static int c_builtin_lt(PyObject *al, PyObject *vm) {
    (void)vm;
    if (ensure_cached_singletons() < 0) return -1;
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size < 2) { vm_error("AL underflow: < requires 2 values"); return -1; }

    PyObject *b = al_pop(al);
    PyObject *a = al_pop(al);
    if (!a || !b) { Py_XDECREF(a); Py_XDECREF(b); return -1; }

    /* Exact type match required */
    if (Py_TYPE(a) != Py_TYPE(b)) {
        vm_error("Type mismatch in <: cannot compare %s and %s",
                 Py_TYPE(a)->tp_name, Py_TYPE(b)->tp_name);
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }

    if (!PyLong_Check(a) && !PyUnicode_Check(a)) {
        vm_error("Cannot compare type %s with <", Py_TYPE(a)->tp_name);
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }

    int cmp = PyObject_RichCompareBool(a, b, Py_LT);
    Py_DECREF(a); Py_DECREF(b);
    if (cmp < 0) return -1;

    PyObject *result = cmp ? cached_true_val : cached_false_val;
    return PyList_Append(al, result);
}

static int c_builtin_add(PyObject *al, PyObject *vm) {
    (void)vm;
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size < 2) { vm_error("AL underflow: + requires 2 values"); return -1; }

    PyObject *b = al_pop(al);
    PyObject *a = al_pop(al);
    if (!a || !b) { Py_XDECREF(a); Py_XDECREF(b); return -1; }

    if (!PyLong_Check(a) || !PyLong_Check(b)) {
        vm_error("Type error in +: expected int, got %s and %s",
                 Py_TYPE(a)->tp_name, Py_TYPE(b)->tp_name);
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }

    PyObject *result = PyNumber_Add(a, b);
    Py_DECREF(a); Py_DECREF(b);
    if (!result) return -1;

    int rc = PyList_Append(al, result);
    Py_DECREF(result);
    return rc;
}

static int c_builtin_subtract(PyObject *al, PyObject *vm) {
    (void)vm;
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size < 2) { vm_error("AL underflow: - requires 2 values"); return -1; }

    PyObject *b = al_pop(al);
    PyObject *a = al_pop(al);
    if (!a || !b) { Py_XDECREF(a); Py_XDECREF(b); return -1; }

    if (!PyLong_Check(a) || !PyLong_Check(b)) {
        vm_error("Type error in -: expected int, got %s and %s",
                 Py_TYPE(a)->tp_name, Py_TYPE(b)->tp_name);
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }

    PyObject *result = PyNumber_Subtract(a, b);
    Py_DECREF(a); Py_DECREF(b);
    if (!result) return -1;

    int rc = PyList_Append(al, result);
    Py_DECREF(result);
    return rc;
}

static int c_builtin_multiply(PyObject *al, PyObject *vm) {
    (void)vm;
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size < 2) { vm_error("AL underflow: * requires 2 values"); return -1; }

    PyObject *b = al_pop(al);
    PyObject *a = al_pop(al);
    if (!a || !b) { Py_XDECREF(a); Py_XDECREF(b); return -1; }

    if (!PyLong_Check(a) || !PyLong_Check(b)) {
        vm_error("Type error in *: expected int, got %s and %s",
                 Py_TYPE(a)->tp_name, Py_TYPE(b)->tp_name);
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }

    PyObject *result = PyNumber_Multiply(a, b);
    Py_DECREF(a); Py_DECREF(b);
    if (!result) return -1;

    int rc = PyList_Append(al, result);
    Py_DECREF(result);
    return rc;
}

static int c_builtin_divide(PyObject *al, PyObject *vm) {
    (void)vm;
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size < 2) { vm_error("AL underflow: / requires 2 values"); return -1; }

    PyObject *b = al_pop(al);
    PyObject *a = al_pop(al);
    if (!a || !b) { Py_XDECREF(a); Py_XDECREF(b); return -1; }

    if (!PyLong_Check(a) || !PyLong_Check(b)) {
        vm_error("Type error in /: expected int, got %s and %s",
                 Py_TYPE(a)->tp_name, Py_TYPE(b)->tp_name);
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }

    int is_zero = PyLong_IsZero(b);
    if (is_zero == 1) {
        vm_error("Division by zero");
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }
    if (is_zero < 0) { Py_DECREF(a); Py_DECREF(b); return -1; }

    PyObject *result = PyNumber_FloorDivide(a, b);
    Py_DECREF(a); Py_DECREF(b);
    if (!result) return -1;

    int rc = PyList_Append(al, result);
    Py_DECREF(result);
    return rc;
}

static int c_builtin_modulo(PyObject *al, PyObject *vm) {
    (void)vm;
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size < 2) { vm_error("AL underflow: %% requires 2 values"); return -1; }

    PyObject *b = al_pop(al);
    PyObject *a = al_pop(al);
    if (!a || !b) { Py_XDECREF(a); Py_XDECREF(b); return -1; }

    if (!PyLong_Check(a) || !PyLong_Check(b)) {
        vm_error("Type error in %%: expected int, got %s and %s",
                 Py_TYPE(a)->tp_name, Py_TYPE(b)->tp_name);
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }

    int is_zero = PyLong_IsZero(b);
    if (is_zero == 1) {
        vm_error("Division by zero");
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }
    if (is_zero < 0) { Py_DECREF(a); Py_DECREF(b); return -1; }

    PyObject *result = PyNumber_Remainder(a, b);
    Py_DECREF(a); Py_DECREF(b);
    if (!result) return -1;

    int rc = PyList_Append(al, result);
    Py_DECREF(result);
    return rc;
}

static int c_builtin_concat(PyObject *al, PyObject *vm) {
    (void)vm;
    Py_ssize_t size = PyList_GET_SIZE(al);
    if (size < 2) { vm_error("AL underflow: concat requires 2 values"); return -1; }

    PyObject *b = al_pop(al);
    PyObject *a = al_pop(al);
    if (!a || !b) { Py_XDECREF(a); Py_XDECREF(b); return -1; }

    if (!PyUnicode_Check(a) || !PyUnicode_Check(b)) {
        vm_error("Type error in concat: expected string, got %s and %s",
                 Py_TYPE(a)->tp_name, Py_TYPE(b)->tp_name);
        Py_DECREF(a); Py_DECREF(b);
        return -1;
    }

    PyObject *result = PyUnicode_Concat(a, b);
    Py_DECREF(a); Py_DECREF(b);
    if (!result) return -1;

    int rc = PyList_Append(al, result);
    Py_DECREF(result);
    return rc;
}

static int c_builtin_to_string(PyObject *al, PyObject *vm) {
    (void)vm;
    PyObject *value = al_pop(al);
    if (!value) return -1;

    if (!PyLong_Check(value)) {
        vm_error("Type error in toString: expected int, got %s",
                 Py_TYPE(value)->tp_name);
        Py_DECREF(value);
        return -1;
    }

    PyObject *result = PyObject_Str(value);
    Py_DECREF(value);
    if (!result) return -1;

    int rc = PyList_Append(al, result);
    Py_DECREF(result);
    return rc;
}

static int c_builtin_to_int(PyObject *al, PyObject *vm) {
    (void)vm;
    if (ensure_cached_singletons() < 0) return -1;
    PyObject *value = al_pop(al);
    if (!value) return -1;

    if (!PyUnicode_Check(value)) {
        vm_error("Type error in toInt: expected string, got %s",
                 Py_TYPE(value)->tp_name);
        Py_DECREF(value);
        return -1;
    }

    PyObject *result = PyLong_FromUnicodeObject(value, 10);
    Py_DECREF(value);
    if (!result) {
        /* Parse failure -> push Nil instead of raising */
        PyErr_Clear();
        return PyList_Append(al, cached_nil_val);
    }

    int rc = PyList_Append(al, result);
    Py_DECREF(result);
    return rc;
}

/* ==================== Block Type Checking ==================== */

/* Check if obj is any block type (CBlock, CBuiltinBlock, Python Block,
 * Python BuiltinBlock).  Returns 1 if block, 0 if not, -1 on error. */
static int is_any_block(PyObject *obj) {
    if (CBlock_Check(obj) || CBuiltinBlock_Check(obj))
        return 1;

    int r = rf_isinstance(obj, (PyTypeObject *)cached_block_class,
                          &_chain_block_ic);
    if (r != 0) return r;  /* 1 or -1 */

    return rf_isinstance(obj, (PyTypeObject *)cached_builtin_block_class,
                         &_chain_builtin_ic);
}

/* Execute any block type.  Returns 0 on success, -1 on error. */
static int execute_block(PyObject *thing, PyObject *al, PyObject *vm) {
    if (CBlock_Check(thing)) {
        PyObject *store = CVMBase_GET_STORE(vm);
        return CBlock_execute_internal((CBlockObject *)thing, vm, al, store);
    }
    if (CBuiltinBlock_Check(thing)) {
        return ((CBuiltinBlockObject *)thing)->fn(al, vm);
    }
    /* Python Block or BuiltinBlock — call execute via method dispatch */
    PyObject *result = PyObject_CallMethod(thing, "execute", "O", vm);
    if (!result) return -1;
    Py_DECREF(result);
    return 0;
}

/* ==================== builtin_block / builtin_chain ==================== */

static int c_builtin_block(PyObject *al, PyObject *vm) {
    PyObject *current_block = CVMBase_GET_CURRENT_BLOCK(vm);
    if (current_block == Py_None || current_block == NULL) {
        vm_error(">block called at top-level (no current block)");
        return -1;
    }
    return PyList_Append(al, current_block);
}

static int c_builtin_chain(PyObject *al, PyObject *vm) {
    if (ensure_cached_singletons() < 0) return -1;

    PyObject *thing = al_pop(al);
    if (!thing) return -1;

    int is_block = is_any_block(thing);
    if (is_block < 0) { Py_DECREF(thing); return -1; }

    while (is_block) {
        int rc = execute_block(thing, al, vm);
        Py_DECREF(thing);
        if (rc < 0) return -1;

        /* Check if AL top is another block */
        Py_ssize_t size = PyList_GET_SIZE(al);
        if (size == 0) return 0;

        PyObject *top = PyList_GET_ITEM(al, size - 1);
        is_block = is_any_block(top);
        if (is_block < 0) return -1;
        if (!is_block) return 0;

        thing = al_pop(al);
        if (!thing) return -1;
    }

    /* Not a block — push back */
    int rc = PyList_Append(al, thing);
    Py_DECREF(thing);
    return rc;
}

/* ==================== CBuiltinBlock_populate ==================== */

int CBuiltinBlock_populate(PyObject *store_root) {
    struct { const char *name; CBuiltinFn fn; } builtins[] = {
        {"block", c_builtin_block},
        {"chain", c_builtin_chain},
        {"choose", c_builtin_choose},
        {"isNil", c_builtin_is_nil},
        {"isVoid", c_builtin_is_void},
        {"<", c_builtin_lt},
        {"+", c_builtin_add},
        {"-", c_builtin_subtract},
        {"*", c_builtin_multiply},
        {"/", c_builtin_divide},
        {"%", c_builtin_modulo},
        {"concat", c_builtin_concat},
        {"toString", c_builtin_to_string},
        {"toInt", c_builtin_to_int},
        {NULL, NULL}
    };

    for (int i = 0; builtins[i].name; i++) {
        PyObject *cbb = CBuiltinBlock_New(builtins[i].name, builtins[i].fn);
        if (!cbb) return -1;
        PyObject *cell = Cell_NewVoid();
        if (!cell) { Py_DECREF(cbb); return -1; }
        Py_INCREF(cbb);
        Cell_SET_VALUE(cell, cbb);
        Py_DECREF(cbb);
        PyObject *key = PyUnicode_FromString(builtins[i].name);
        if (!key) { Py_DECREF(cell); return -1; }
        if (PyDict_SetItem(store_root, key, cell) < 0) {
            Py_DECREF(key); Py_DECREF(cell); return -1;
        }
        Py_DECREF(key);
        Py_DECREF(cell);
    }
    return 0;
}
