use pyo3::prelude::*;
use pyo3::types::PyDict;

// ==================== Cell ====================

/// A Cell in the hierarchical graph.
///
/// Has two orthogonal components:
/// - value: The payload (any Python object)
/// - children: Dict of sub-paths to child Cells
#[pyclass(name = "Cell")]
#[derive(Clone)]
struct RustCell {
    #[pyo3(get, set)]
    value: PyObject,
    #[pyo3(get)]
    children: PyObject, // Python dict
}

#[pymethods]
impl RustCell {
    #[new]
    #[pyo3(signature = (value=None))]
    fn new(py: Python<'_>, value: Option<PyObject>) -> PyResult<Self> {
        let val = match value {
            Some(v) => {
                // If value is Python None, treat as Void
                if v.is_none(py) {
                    get_void(py)?
                } else {
                    v
                }
            }
            None => get_void(py)?,
        };
        let children = PyDict::new(py).into_pyobject(py)?.unbind().into();
        Ok(RustCell {
            value: val,
            children,
        })
    }

    fn __repr__(&self, py: Python<'_>) -> PyResult<String> {
        let value_repr = self.value.bind(py).repr()?.to_string();
        Ok(format!("Cell(value={})", value_repr))
    }
}

// ==================== CellRef ====================

/// Reference to a Cell (not the value, the Cell itself).
#[pyclass(name = "CellRef")]
#[derive(Clone)]
struct RustCellRef {
    cell_obj: PyObject,
}

#[pymethods]
impl RustCellRef {
    #[new]
    #[pyo3(signature = (cell))]
    fn new(cell: PyObject) -> Self {
        RustCellRef { cell_obj: cell }
    }

    #[getter]
    fn cell(&self, py: Python<'_>) -> PyObject {
        self.cell_obj.clone_ref(py)
    }

    fn __repr__(&self, py: Python<'_>) -> String {
        let id = self.cell_obj.as_ptr() as usize;
        format!("CellRef({})", id)
    }
}

// ==================== Helper functions ====================

/// Get the Void singleton from soma.vm
fn get_void(py: Python<'_>) -> PyResult<PyObject> {
    let vm = py.import("soma.vm")?;
    Ok(vm.getattr("Void")?.unbind())
}

/// Get the VoidSingleton class from soma.vm
fn get_void_class(py: Python<'_>) -> PyResult<PyObject> {
    let vm = py.import("soma.vm")?;
    Ok(vm.getattr("VoidSingleton")?.unbind())
}

/// Get soma.vm.RuntimeError class
fn get_runtime_error_class(py: Python<'_>) -> PyResult<PyObject> {
    let vm = py.import("soma.vm")?;
    Ok(vm.getattr("RuntimeError")?.unbind())
}

/// Raise soma.vm.RuntimeError
fn vm_error(py: Python<'_>, msg: String) -> PyErr {
    match get_runtime_error_class(py) {
        Ok(cls) => match cls.call1(py, (msg,)) {
            Ok(exc) => PyErr::from_value(exc.into_bound(py)),
            Err(e) => e,
        },
        Err(e) => e,
    }
}

/// Check if obj is an instance of CellRef
#[inline]
fn is_cellref(py: Python<'_>, obj: &PyObject) -> bool {
    obj.bind(py).is_instance_of::<RustCellRef>()
}

/// Check if obj is a VoidSingleton instance
#[inline]
fn is_void_singleton(py: Python<'_>, obj: &PyObject) -> PyResult<bool> {
    let cls = get_void_class(py)?;
    Ok(obj.bind(py).is_instance(cls.bind(py))?)
}

/// Follow a CellRef: extract the .cell_obj field.
/// Returns the inner Cell PyObject.
#[inline]
fn follow_cellref(py: Python<'_>, cellref_obj: &PyObject) -> PyResult<PyObject> {
    // Extract the RustCellRef and get the cell_obj
    let cr: PyRef<RustCellRef> = cellref_obj.extract(py)?;
    Ok(cr.cell_obj.clone_ref(py))
}

/// Get cell.value from a RustCell PyObject
#[inline]
fn cell_get_value(py: Python<'_>, cell: &PyObject) -> PyResult<PyObject> {
    let c: PyRef<RustCell> = cell.extract(py)?;
    Ok(c.value.clone_ref(py))
}

/// Set cell.value on a RustCell PyObject
#[inline]
fn cell_set_value(py: Python<'_>, cell: &PyObject, value: PyObject) -> PyResult<()> {
    let mut c: PyRefMut<RustCell> = cell.extract(py)?;
    c.value = value;
    Ok(())
}

/// Get cell.children dict from a RustCell PyObject
#[inline]
fn cell_get_children(py: Python<'_>, cell: &PyObject) -> PyResult<PyObject> {
    let c: PyRef<RustCell> = cell.extract(py)?;
    Ok(c.children.clone_ref(py))
}

/// Create a new Cell with Void value
#[inline]
fn make_void_cell(py: Python<'_>) -> PyResult<PyObject> {
    let void = get_void(py)?;
    let cell = RustCell::new(py, Some(void))?;
    Ok(Py::new(py, cell)?.into_any())
}

// ==================== Store ====================

/// Global hierarchical Cell graph.
#[pyclass(name = "Store", subclass)]
struct RustStore {
    #[pyo3(get)]
    root: PyObject, // Python dict
}

#[pymethods]
impl RustStore {
    #[new]
    fn new(py: Python<'_>) -> PyResult<Self> {
        let root = PyDict::new(py).into_pyobject(py)?.unbind().into();
        let store = RustStore { root };
        // Call _populate_builtins (may be overridden in Python subclass)
        // We do this via the Python __init__ protocol instead
        Ok(store)
    }

    /// Called after __init__ — Python subclasses can override this.
    /// Default implementation populates builtins.
    #[pyo3(name = "_populate_builtins")]
    fn populate_builtins(slf: &Bound<'_, Self>, py: Python<'_>) -> PyResult<()> {
        // Import all the builtins from soma.vm
        let vm = py.import("soma.vm")?;

        let root_dict = slf.borrow().root.clone_ref(py);
        let root = root_dict.bind(py).downcast::<PyDict>()?;

        // Helper to create Cell with a value and insert into root
        macro_rules! set_builtin {
            ($name:expr, $value:expr) => {
                let cell = make_cell_with_value(py, $value)?;
                root.set_item($name, cell)?;
            };
        }

        // Core control flow
        let builtin_block_cls = vm.getattr("BuiltinBlock")?;
        let builtin_block_fn = vm.getattr("builtin_block")?;
        let builtin_choose_fn = vm.getattr("builtin_choose")?;
        let builtin_chain_fn = vm.getattr("builtin_chain")?;

        set_builtin!("block", builtin_block_cls.call1(("block", builtin_block_fn))?.unbind());
        set_builtin!("choose", builtin_block_cls.call1(("choose", builtin_choose_fn))?.unbind());
        set_builtin!("chain", builtin_block_cls.call1(("chain", builtin_chain_fn))?.unbind());

        // Boolean constants and special values
        set_builtin!("True", vm.getattr("True_")?.unbind());
        set_builtin!("False", vm.getattr("False_")?.unbind());
        set_builtin!("Nil", vm.getattr("Nil")?.unbind());
        set_builtin!("Void", vm.getattr("Void")?.unbind());

        // Comparison operators
        let builtin_lt_fn = vm.getattr("builtin_lt")?;
        set_builtin!("<", builtin_block_cls.call1(("<", builtin_lt_fn))?.unbind());

        // Arithmetic operators
        let builtin_add_fn = vm.getattr("builtin_add")?;
        let builtin_subtract_fn = vm.getattr("builtin_subtract")?;
        let builtin_multiply_fn = vm.getattr("builtin_multiply")?;
        let builtin_divide_fn = vm.getattr("builtin_divide")?;
        let builtin_modulo_fn = vm.getattr("builtin_modulo")?;
        set_builtin!("+", builtin_block_cls.call1(("+", builtin_add_fn))?.unbind());
        set_builtin!("-", builtin_block_cls.call1(("-", builtin_subtract_fn))?.unbind());
        set_builtin!("*", builtin_block_cls.call1(("*", builtin_multiply_fn))?.unbind());
        set_builtin!("/", builtin_block_cls.call1(("/", builtin_divide_fn))?.unbind());
        set_builtin!("%", builtin_block_cls.call1(("%", builtin_modulo_fn))?.unbind());

        // I/O operations
        let builtin_print_fn = vm.getattr("builtin_print")?;
        let builtin_read_line_fn = vm.getattr("builtin_read_line")?;
        set_builtin!("print", builtin_block_cls.call1(("print", builtin_print_fn))?.unbind());
        set_builtin!("readLine", builtin_block_cls.call1(("readLine", builtin_read_line_fn))?.unbind());

        // Debug utilities
        let debug_cell = make_void_cell(py)?;
        {
            let debug_children = cell_get_children(py, &debug_cell)?;
            let debug_dict = debug_children.bind(py).downcast::<PyDict>()?;

            // debug.al.dump
            let al_cell = make_void_cell(py)?;
            let al_children = cell_get_children(py, &al_cell)?;
            let al_dict = al_children.bind(py).downcast::<PyDict>()?;
            let builtin_debug_al_dump_fn = vm.getattr("builtin_debug_al_dump")?;
            let dump_cell = make_cell_with_value(py, builtin_block_cls.call1(("debug.al.dump", builtin_debug_al_dump_fn))?.unbind())?;
            al_dict.set_item("dump", dump_cell)?;
            debug_dict.set_item("al", al_cell)?;

            // debug.chain, debug.choose, debug.error
            let builtin_debug_chain_fn = vm.getattr("builtin_debug_chain")?;
            let builtin_debug_choose_fn = vm.getattr("builtin_debug_choose")?;
            let builtin_debug_error_fn = vm.getattr("builtin_debug_error")?;
            debug_dict.set_item("chain", make_cell_with_value(py, builtin_block_cls.call1(("debug.chain", builtin_debug_chain_fn))?.unbind())?)?;
            debug_dict.set_item("choose", make_cell_with_value(py, builtin_block_cls.call1(("debug.choose", builtin_debug_choose_fn))?.unbind())?)?;
            debug_dict.set_item("error", make_cell_with_value(py, builtin_block_cls.call1(("debug.error", builtin_debug_error_fn))?.unbind())?)?;

            // debug.type, debug.id
            let builtin_debug_type_fn = vm.getattr("builtin_debug_type")?;
            let builtin_debug_id_fn = vm.getattr("builtin_debug_id")?;
            debug_dict.set_item("type", make_cell_with_value(py, builtin_block_cls.call1(("debug.type", builtin_debug_type_fn))?.unbind())?)?;
            debug_dict.set_item("id", make_cell_with_value(py, builtin_block_cls.call1(("debug.id", builtin_debug_id_fn))?.unbind())?)?;

            // debug.graph.dump, debug.graph.draw
            let graph_cell = make_void_cell(py)?;
            let graph_children = cell_get_children(py, &graph_cell)?;
            let graph_dict = graph_children.bind(py).downcast::<PyDict>()?;
            let builtin_debug_graph_dump_fn = vm.getattr("builtin_debug_graph_dump")?;
            let builtin_debug_graph_draw_fn = vm.getattr("builtin_debug_graph_draw")?;
            graph_dict.set_item("dump", make_cell_with_value(py, builtin_block_cls.call1(("debug.graph.dump", builtin_debug_graph_dump_fn))?.unbind())?)?;
            graph_dict.set_item("draw", make_cell_with_value(py, builtin_block_cls.call1(("debug.graph.draw", builtin_debug_graph_draw_fn))?.unbind())?)?;
            debug_dict.set_item("graph", graph_cell)?;
        }
        root.set_item("debug", debug_cell)?;

        // String operations
        let builtin_concat_fn = vm.getattr("builtin_concat")?;
        set_builtin!("concat", builtin_block_cls.call1(("concat", builtin_concat_fn))?.unbind());

        // Type conversions
        let builtin_to_string_fn = vm.getattr("builtin_to_string")?;
        let builtin_to_int_fn = vm.getattr("builtin_to_int")?;
        set_builtin!("toString", builtin_block_cls.call1(("toString", builtin_to_string_fn))?.unbind());
        set_builtin!("toInt", builtin_block_cls.call1(("toInt", builtin_to_int_fn))?.unbind());

        // Type predicates
        let builtin_is_void_fn = vm.getattr("builtin_is_void")?;
        let builtin_is_nil_fn = vm.getattr("builtin_is_nil")?;
        set_builtin!("isVoid", builtin_block_cls.call1(("isVoid", builtin_is_void_fn))?.unbind());
        set_builtin!("isNil", builtin_block_cls.call1(("isNil", builtin_is_nil_fn))?.unbind());

        // Extension system
        let builtin_use_fn = vm.getattr("builtin_use")?;
        set_builtin!("use", builtin_block_cls.call1(("use", builtin_use_fn))?.unbind());

        Ok(())
    }

    fn read_value(&self, py: Python<'_>, components: Vec<String>) -> PyResult<PyObject> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        match store_get_cell(py, root, &components)? {
            Some(cell) => cell_get_value(py, &cell),
            None => {
                let path_str = components.iter().map(|c| c.as_str()).collect::<Vec<_>>().join(".");
                Err(vm_error(py, format!(
                    "Undefined Store path: '{}'\n  Path was never set. Did you mean to:\n    - Initialize it first: () !{}\n    - Set a nested value: <value> !{}.<child>\n    - Check a different path?\n  Hint: Auto-vivified intermediate paths can be read after writing to children.\n        Example: 42 !a.b.c creates 'a' and 'a.b' with Void, which can be read.",
                    path_str, path_str, path_str
                )))
            }
        }
    }

    fn read_ref(&self, py: Python<'_>, components: Vec<String>) -> PyResult<PyObject> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        let cell = store_get_or_create_cell(py, root, &components)?;
        let cr = RustCellRef { cell_obj: cell };
        Ok(Py::new(py, cr)?.into_any())
    }

    fn write_value(&self, py: Python<'_>, components: Vec<String>, value: PyObject) -> PyResult<()> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        let cell = store_get_or_create_cell(py, root, &components)?;

        let current_value = cell_get_value(py, &cell)?;
        if is_cellref(py, &current_value) && !is_cellref(py, &value) {
            // Write through CellRef
            let target = follow_cellref(py, &current_value)?;
            cell_set_value(py, &target, value)?;
        } else {
            cell_set_value(py, &cell, value)?;
        }
        Ok(())
    }

    fn write_ref(&self, py: Python<'_>, components: Vec<String>, value: PyObject) -> PyResult<()> {
        let root = self.root.bind(py).downcast::<PyDict>()?;

        if is_void_singleton(py, &value)? {
            store_delete_cell(py, root, &components)?;
        } else {
            let cell = store_get_or_create_cell(py, root, &components)?;
            cell_set_value(py, &cell, value)?;
            // Clear children
            let children = cell_get_children(py, &cell)?;
            let children_dict = children.bind(py).downcast::<PyDict>()?;
            children_dict.clear();
        }
        Ok(())
    }

    fn _get_cell(&self, py: Python<'_>, components: Vec<String>) -> PyResult<Option<PyObject>> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        store_get_cell(py, root, &components)
    }

    fn _get_or_create_cell(&self, py: Python<'_>, components: Vec<String>) -> PyResult<PyObject> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        store_get_or_create_cell(py, root, &components)
    }
}

/// Helper: create a Cell with a given value
fn make_cell_with_value(py: Python<'_>, value: PyObject) -> PyResult<PyObject> {
    let cell = RustCell::new(py, Some(value))?;
    Ok(Py::new(py, cell)?.into_any())
}

/// Store._get_cell implementation
fn store_get_cell(
    py: Python<'_>,
    root: &Bound<'_, PyDict>,
    components: &[String],
) -> PyResult<Option<PyObject>> {
    if components.is_empty() {
        return Ok(None);
    }

    let mut current_dict: Bound<'_, PyDict> = root.clone();

    for component in &components[..components.len() - 1] {
        match current_dict.get_item(component.as_str())? {
            None => return Ok(None),
            Some(cell_bound) => {
                let cell: PyObject = cell_bound.unbind();
                // CellRef dereferencing during traversal
                let val = cell_get_value(py, &cell)?;
                let actual_cell = if is_cellref(py, &val) {
                    follow_cellref(py, &val)?
                } else {
                    cell
                };
                let children = cell_get_children(py, &actual_cell)?;
                current_dict = children.bind(py).downcast::<PyDict>()?.clone();
            }
        }
    }

    let final_comp = &components[components.len() - 1];
    match current_dict.get_item(final_comp.as_str())? {
        Some(cell) => Ok(Some(cell.unbind())),
        None => Ok(None),
    }
}

/// Store._get_or_create_cell implementation
fn store_get_or_create_cell(
    py: Python<'_>,
    root: &Bound<'_, PyDict>,
    components: &[String],
) -> PyResult<PyObject> {
    if components.is_empty() {
        return Err(vm_error(py, "Cannot get cell with empty path".to_string()));
    }

    let mut current_dict: Bound<'_, PyDict> = root.clone();

    for component in &components[..components.len() - 1] {
        if current_dict.get_item(component.as_str())?.is_none() {
            let new_cell = make_void_cell(py)?;
            current_dict.set_item(component.as_str(), &new_cell)?;
        }
        let cell_bound = current_dict.get_item(component.as_str())?.unwrap();
        let cell: PyObject = cell_bound.unbind();

        // CellRef dereferencing during traversal
        let val = cell_get_value(py, &cell)?;
        let actual_cell = if is_cellref(py, &val) {
            follow_cellref(py, &val)?
        } else {
            cell
        };
        let children = cell_get_children(py, &actual_cell)?;
        current_dict = children.bind(py).downcast::<PyDict>()?.clone();
    }

    let final_comp = &components[components.len() - 1];
    if current_dict.get_item(final_comp.as_str())?.is_none() {
        let new_cell = make_void_cell(py)?;
        current_dict.set_item(final_comp.as_str(), &new_cell)?;
    }
    let result = current_dict.get_item(final_comp.as_str())?.unwrap();
    Ok(result.unbind())
}

/// Store._delete_cell implementation
fn store_delete_cell(
    py: Python<'_>,
    root: &Bound<'_, PyDict>,
    components: &[String],
) -> PyResult<()> {
    if components.is_empty() {
        return Ok(());
    }

    let mut current_dict: Bound<'_, PyDict> = root.clone();
    for component in &components[..components.len() - 1] {
        match current_dict.get_item(component.as_str())? {
            None => return Ok(()),
            Some(cell_bound) => {
                let cell: PyObject = cell_bound.unbind();
                let children = cell_get_children(py, &cell)?;
                current_dict = children.bind(py).downcast::<PyDict>()?.clone();
            }
        }
    }

    let final_comp = &components[components.len() - 1];
    if current_dict.contains(final_comp.as_str())? {
        current_dict.del_item(final_comp.as_str())?;
    }
    Ok(())
}


// ==================== Register ====================

/// Block-local hierarchical Cell graph.
#[pyclass(name = "Register")]
struct RustRegister {
    #[pyo3(get)]
    root: PyObject, // Python dict
}

#[pymethods]
impl RustRegister {
    #[new]
    fn new(py: Python<'_>) -> PyResult<Self> {
        let root = PyDict::new(py).into_pyobject(py)?.unbind().into();
        Ok(RustRegister { root })
    }

    fn read_value(&self, py: Python<'_>, components: Vec<String>) -> PyResult<PyObject> {
        self.validate_path(py, &components)?;
        let root = self.root.bind(py).downcast::<PyDict>()?;
        match register_get_cell(py, root, &components)? {
            Some(cell) => cell_get_value(py, &cell),
            None => {
                let path_str = if components.len() > 1 {
                    components[1..].join(".")
                } else {
                    String::new()
                };
                Err(vm_error(py, format!(
                    "Undefined Register path: '_.{}'\n  Register paths must be written before reading.\n  Did you forget: <value> !_.{}?",
                    path_str, path_str
                )))
            }
        }
    }

    fn write_value(&self, py: Python<'_>, components: Vec<String>, value: PyObject) -> PyResult<()> {
        self.validate_path(py, &components)?;
        let root = self.root.bind(py).downcast::<PyDict>()?;
        let cell = register_get_or_create_cell(py, root, &components)?;

        let current_value = cell_get_value(py, &cell)?;
        if is_cellref(py, &current_value) && !is_cellref(py, &value) {
            let target = follow_cellref(py, &current_value)?;
            cell_set_value(py, &target, value)?;
        } else {
            cell_set_value(py, &cell, value)?;
        }
        Ok(())
    }

    fn read_ref(&self, py: Python<'_>, components: Vec<String>) -> PyResult<PyObject> {
        self.validate_path(py, &components)?;
        let root = self.root.bind(py).downcast::<PyDict>()?;
        let cell = register_get_or_create_cell(py, root, &components)?;
        let cr = RustCellRef { cell_obj: cell };
        Ok(Py::new(py, cr)?.into_any())
    }

    fn write_ref(&self, py: Python<'_>, components: Vec<String>, value: PyObject) -> PyResult<()> {
        self.validate_path(py, &components)?;
        let root = self.root.bind(py).downcast::<PyDict>()?;

        if is_void_singleton(py, &value)? {
            register_delete_cell(py, root, &components)?;
        } else {
            let cell = register_get_or_create_cell(py, root, &components)?;
            cell_set_value(py, &cell, value)?;
            let children = cell_get_children(py, &cell)?;
            let children_dict = children.bind(py).downcast::<PyDict>()?;
            children_dict.clear();
        }
        Ok(())
    }

    fn _validate_register_path(&self, py: Python<'_>, components: Vec<String>) -> PyResult<()> {
        self.validate_path(py, &components)
    }

    fn _get_cell(&self, py: Python<'_>, components: Vec<String>) -> PyResult<Option<PyObject>> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        register_get_cell(py, root, &components)
    }

    fn _get_or_create_cell(&self, py: Python<'_>, components: Vec<String>) -> PyResult<PyObject> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        register_get_or_create_cell(py, root, &components)
    }

    #[pyo3(signature = (components, auto_vivify=false))]
    fn _resolve_register_root(
        &self,
        py: Python<'_>,
        components: Vec<String>,
        auto_vivify: bool,
    ) -> PyResult<Option<PyObject>> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        resolve_register_root(py, root, &components, auto_vivify)
    }

    fn _delete_cell(&self, py: Python<'_>, components: Vec<String>) -> PyResult<()> {
        let root = self.root.bind(py).downcast::<PyDict>()?;
        register_delete_cell(py, root, &components)
    }
}

impl RustRegister {
    fn validate_path(&self, py: Python<'_>, components: &[String]) -> PyResult<()> {
        if components.is_empty() {
            return Err(vm_error(py, "Empty Register path not allowed".to_string()));
        }
        if components[0] != "_" {
            if components[0].starts_with('_') {
                return Err(vm_error(py, format!(
                    "Invalid Register path '{}': use '_' for root or '_.{}' for child",
                    components[0],
                    &components[0][1..]
                )));
            } else {
                return Err(vm_error(py, format!(
                    "Register paths must start with '_', got: {}",
                    components.join(".")
                )));
            }
        }
        Ok(())
    }
}

/// Resolve the Register root and handle CellRef dereferencing.
/// Returns the children dict to start traversal from, or None.
fn resolve_register_root(
    py: Python<'_>,
    root: &Bound<'_, PyDict>,
    components: &[String],
    auto_vivify: bool,
) -> PyResult<Option<PyObject>> {
    if components.is_empty() {
        return Err(vm_error(py, "Empty path not allowed".to_string()));
    }

    if components[0] != "_" {
        return Err(vm_error(py, format!(
            "Register paths must start with '_', got: {:?}",
            components
        )));
    }

    // Get or create root Cell
    match root.get_item("_")? {
        None => {
            if !auto_vivify {
                return Ok(None);
            }
            let cell = make_void_cell(py)?;
            root.set_item("_", &cell)?;
        }
        Some(_) => {}
    }

    let root_cell: PyObject = root.get_item("_")?.unwrap().unbind();

    // Context-passing: If root's value is a CellRef, follow it
    let val = cell_get_value(py, &root_cell)?;
    let actual_root = if is_cellref(py, &val) {
        follow_cellref(py, &val)?
    } else {
        root_cell
    };

    let children = cell_get_children(py, &actual_root)?;
    Ok(Some(children))
}

/// Register._get_cell implementation
fn register_get_cell(
    py: Python<'_>,
    root: &Bound<'_, PyDict>,
    components: &[String],
) -> PyResult<Option<PyObject>> {
    if components.is_empty() {
        return Ok(None);
    }

    // Accessing "_" itself
    if components.len() == 1 {
        match root.get_item("_")? {
            None => return Ok(None),
            Some(root_cell_bound) => {
                let root_cell: PyObject = root_cell_bound.unbind();
                let val = cell_get_value(py, &root_cell)?;
                if is_cellref(py, &val) {
                    return Ok(Some(follow_cellref(py, &val)?));
                }
                return Ok(Some(root_cell));
            }
        }
    }

    // Resolve root and get starting point for traversal
    let children = match resolve_register_root(py, root, components, false)? {
        None => return Ok(None),
        Some(c) => c,
    };
    let mut current_dict = children.bind(py).downcast::<PyDict>()?.clone();

    // Traverse path (with CellRef dereferencing at each step)
    for component in &components[1..components.len() - 1] {
        match current_dict.get_item(component.as_str())? {
            None => return Ok(None),
            Some(cell_bound) => {
                let cell: PyObject = cell_bound.unbind();
                let val = cell_get_value(py, &cell)?;
                let actual_cell = if is_cellref(py, &val) {
                    follow_cellref(py, &val)?
                } else {
                    cell
                };
                let children = cell_get_children(py, &actual_cell)?;
                current_dict = children.bind(py).downcast::<PyDict>()?.clone();
            }
        }
    }

    let final_comp = &components[components.len() - 1];
    match current_dict.get_item(final_comp.as_str())? {
        Some(cell) => Ok(Some(cell.unbind())),
        None => Ok(None),
    }
}

/// Register._get_or_create_cell implementation
fn register_get_or_create_cell(
    py: Python<'_>,
    root: &Bound<'_, PyDict>,
    components: &[String],
) -> PyResult<PyObject> {
    if components.is_empty() {
        return Err(vm_error(py, "Cannot get cell with empty path".to_string()));
    }

    // Accessing "_" itself
    if components.len() == 1 {
        if root.get_item("_")?.is_none() {
            let cell = make_void_cell(py)?;
            root.set_item("_", &cell)?;
        }
        let root_cell: PyObject = root.get_item("_")?.unwrap().unbind();
        let val = cell_get_value(py, &root_cell)?;
        if is_cellref(py, &val) {
            return follow_cellref(py, &val);
        }
        return Ok(root_cell);
    }

    // Resolve root (creates if needed)
    let children = resolve_register_root(py, root, components, true)?
        .expect("auto_vivify=true should always return Some");
    let mut current_dict = children.bind(py).downcast::<PyDict>()?.clone();

    // Auto-vivify and traverse path (with CellRef dereferencing)
    for component in &components[1..components.len() - 1] {
        if current_dict.get_item(component.as_str())?.is_none() {
            let new_cell = make_void_cell(py)?;
            current_dict.set_item(component.as_str(), &new_cell)?;
        }
        let cell_bound = current_dict.get_item(component.as_str())?.unwrap();
        let cell: PyObject = cell_bound.unbind();

        let val = cell_get_value(py, &cell)?;
        let actual_cell = if is_cellref(py, &val) {
            follow_cellref(py, &val)?
        } else {
            cell
        };
        let children = cell_get_children(py, &actual_cell)?;
        current_dict = children.bind(py).downcast::<PyDict>()?.clone();
    }

    // Get or create final cell
    let final_comp = &components[components.len() - 1];
    if current_dict.get_item(final_comp.as_str())?.is_none() {
        let new_cell = make_void_cell(py)?;
        current_dict.set_item(final_comp.as_str(), &new_cell)?;
    }
    let result = current_dict.get_item(final_comp.as_str())?.unwrap();
    Ok(result.unbind())
}

/// Register._delete_cell implementation
fn register_delete_cell(
    py: Python<'_>,
    root: &Bound<'_, PyDict>,
    components: &[String],
) -> PyResult<()> {
    if components.is_empty() {
        return Ok(());
    }

    if components.len() == 1 {
        // Delete root "_" entirely
        if root.contains("_")? {
            root.del_item("_")?;
        }
        return Ok(());
    }

    // Navigate to parent
    let root_cell = match root.get_item("_")? {
        None => return Ok(()),
        Some(c) => c.unbind(),
    };
    let children = cell_get_children(py, &root_cell)?;
    let mut current_dict = children.bind(py).downcast::<PyDict>()?.clone();

    for component in &components[1..components.len() - 1] {
        match current_dict.get_item(component.as_str())? {
            None => return Ok(()),
            Some(cell_bound) => {
                let cell: PyObject = cell_bound.unbind();
                let children = cell_get_children(py, &cell)?;
                current_dict = children.bind(py).downcast::<PyDict>()?.clone();
            }
        }
    }

    let final_comp = &components[components.len() - 1];
    if current_dict.contains(final_comp.as_str())? {
        current_dict.del_item(final_comp.as_str())?;
    }
    Ok(())
}


// ==================== Module ====================

#[pymodule]
fn soma_rust(m: &Bound<'_, PyModule>) -> PyResult<()> {
    m.add_class::<RustCell>()?;
    m.add_class::<RustCellRef>()?;
    m.add_class::<RustStore>()?;
    m.add_class::<RustRegister>()?;
    Ok(())
}
