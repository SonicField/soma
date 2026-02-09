"""
Isolated unit tests for Store path operations.

These tests exercise the exact semantics of Store.read_value, Store.write_value,
Store.read_ref, Store.write_ref, and auto-vivification. They serve as the
correctness contract for porting Store to Rust.

To test in isolation, we use a BareStore subclass that skips _populate_builtins,
giving us a clean, empty graph for each test.
"""

import pytest

from soma.vm import (
    Cell,
    CellRef,
    Store,
    Void,
    Nil,
    VoidSingleton,
    RuntimeError as VMRuntimeError,
)


class BareStore(Store):
    """A Store with no builtins, for isolated testing of path operations."""

    def _populate_builtins(self):
        pass  # Skip all builtin population


# ==================== read_value Tests ====================


class TestStoreReadValue:
    """Tests for Store.read_value semantics."""

    def test_read_existing_path(self):
        """Reading an existing path returns its value."""
        store = BareStore()
        store.root["x"] = Cell(value=42)
        assert store.read_value(["x"]) == 42

    def test_read_nonexistent_path_raises(self):
        """Reading a non-existent path raises RuntimeError."""
        store = BareStore()
        with pytest.raises(VMRuntimeError, match="Undefined Store path"):
            store.read_value(["nonexistent"])

    def test_read_auto_vivified_intermediate_returns_void(self):
        """Reading an auto-vivified intermediate cell returns Void."""
        store = BareStore()
        store.write_value(["a", "b", "c"], 99)
        # "a" and "a.b" were auto-vivified with Void
        assert store.read_value(["a"]) is Void
        assert store.read_value(["a", "b"]) is Void
        # "a.b.c" has the written value
        assert store.read_value(["a", "b", "c"]) == 99

    def test_read_string_value(self):
        """Reading a path with a string value returns the string."""
        store = BareStore()
        store.write_value(["msg"], "hello")
        assert store.read_value(["msg"]) == "hello"

    def test_read_nil_value(self):
        """Reading a path with Nil value returns Nil."""
        store = BareStore()
        store.write_value(["empty"], Nil)
        assert store.read_value(["empty"]) is Nil

    def test_read_void_value(self):
        """Reading a path with Void value returns Void."""
        store = BareStore()
        store.write_value(["v"], Void)
        assert store.read_value(["v"]) is Void


# ==================== write_value Tests ====================


class TestStoreWriteValue:
    """Tests for Store.write_value semantics."""

    def test_write_creates_cell(self):
        """Writing to a new path creates the cell."""
        store = BareStore()
        store.write_value(["x"], 42)
        assert store.read_value(["x"]) == 42

    def test_write_overwrites_existing(self):
        """Writing to an existing path overwrites the value."""
        store = BareStore()
        store.write_value(["x"], 1)
        store.write_value(["x"], 2)
        assert store.read_value(["x"]) == 2

    def test_write_creates_nested_path(self):
        """Writing to a nested path auto-vivifies intermediate cells."""
        store = BareStore()
        store.write_value(["a", "b", "c"], 99)
        assert store.read_value(["a", "b", "c"]) == 99

    def test_write_through_cellref(self):
        """If a cell's value is a CellRef, writing a non-CellRef writes through to the target."""
        store = BareStore()
        target = Cell(value="original")
        store.root["ref"] = Cell(value=CellRef(cell=target))

        store.write_value(["ref"], "updated")
        # The write went through to the target cell
        assert target.value == "updated"
        # The cell at "ref" still holds the CellRef
        assert isinstance(store.root["ref"].value, CellRef)

    def test_write_cellref_replaces_existing_cellref(self):
        """Writing a CellRef replaces an existing CellRef (does not write through)."""
        store = BareStore()
        target1 = Cell(value="first")
        target2 = Cell(value="second")
        store.root["ref"] = Cell(value=CellRef(cell=target1))

        new_ref = CellRef(cell=target2)
        store.write_value(["ref"], new_ref)
        # The CellRef was replaced
        assert store.root["ref"].value is new_ref
        assert store.root["ref"].value.cell is target2
        # Original target unchanged
        assert target1.value == "first"

    def test_write_void_is_normal_value(self):
        """Void can be written as a normal value via write_value."""
        store = BareStore()
        store.write_value(["x"], 42)
        store.write_value(["x"], Void)
        assert store.read_value(["x"]) is Void


# ==================== read_ref Tests ====================


class TestStoreReadRef:
    """Tests for Store.read_ref semantics."""

    def test_returns_cellref(self):
        """read_ref returns a CellRef to the cell at the path."""
        store = BareStore()
        store.write_value(["x"], 42)
        ref = store.read_ref(["x"])
        assert isinstance(ref, CellRef)
        assert ref.cell.value == 42

    def test_auto_vivifies_path(self):
        """read_ref auto-vivifies the path if it doesn't exist."""
        store = BareStore()
        ref = store.read_ref(["new", "path"])
        assert isinstance(ref, CellRef)
        assert ref.cell.value is Void

    def test_ref_reflects_mutations(self):
        """A CellRef obtained via read_ref reflects subsequent mutations."""
        store = BareStore()
        store.write_value(["x"], 1)
        ref = store.read_ref(["x"])
        store.write_value(["x"], 2)
        # Since write_value doesn't go through CellRef (no CellRef stored at "x"),
        # it overwrites the value directly
        assert ref.cell.value == 2

    def test_ref_to_existing_cell(self):
        """read_ref to an existing cell returns a ref to that same cell."""
        store = BareStore()
        store.write_value(["x"], "hello")
        ref = store.read_ref(["x"])
        assert ref.cell is store.root["x"]


# ==================== write_ref Tests ====================


class TestStoreWriteRef:
    """Tests for Store.write_ref semantics."""

    def test_replaces_cell(self):
        """write_ref replaces the entire cell (value and children)."""
        store = BareStore()
        store.write_value(["x"], 42)
        store.root["x"].children["child"] = Cell(value="should be gone")

        store.write_ref(["x"], "new-value")
        assert store.read_value(["x"]) == "new-value"
        # Children should be cleared
        assert store.root["x"].children == {}

    def test_writing_void_deletes_cell(self):
        """write_ref with Void deletes the cell (structural deletion)."""
        store = BareStore()
        store.write_value(["x"], 42)
        store.write_ref(["x"], Void)
        with pytest.raises(VMRuntimeError, match="Undefined Store path"):
            store.read_value(["x"])

    def test_delete_nonexistent_is_noop(self):
        """write_ref with Void on a non-existent path is a no-op."""
        store = BareStore()
        # Should not raise
        store.write_ref(["nonexistent"], Void)

    def test_write_ref_creates_cell(self):
        """write_ref creates the cell if it doesn't exist."""
        store = BareStore()
        store.write_ref(["y"], "created")
        assert store.read_value(["y"]) == "created"


# ==================== Nested Path Tests ====================


class TestStoreNestedPaths:
    """Tests for nested path operations."""

    def test_nested_write_and_read(self):
        """Writing to ["a", "b", "c"] creates a hierarchy and reads back correctly."""
        store = BareStore()
        store.write_value(["a", "b", "c"], "deep")
        assert store.read_value(["a", "b", "c"]) == "deep"

    def test_intermediate_cells_exist(self):
        """Writing to a deep path creates intermediate cells."""
        store = BareStore()
        store.write_value(["a", "b", "c"], 1)
        # Intermediate cells exist and have Void
        assert "a" in store.root
        assert "b" in store.root["a"].children
        assert "c" in store.root["a"].children["b"].children

    def test_single_component_path(self):
        """A single-component path works correctly."""
        store = BareStore()
        store.write_value(["solo"], "alone")
        assert store.read_value(["solo"]) == "alone"

    def test_empty_path_get_cell_returns_none(self):
        """_get_cell with empty path returns None."""
        store = BareStore()
        assert store._get_cell([]) is None

    def test_empty_path_get_or_create_raises(self):
        """_get_or_create_cell with empty path raises RuntimeError."""
        store = BareStore()
        with pytest.raises(VMRuntimeError, match="Cannot get cell with empty path"):
            store._get_or_create_cell([])

    def test_multiple_siblings(self):
        """Multiple paths sharing a prefix coexist correctly."""
        store = BareStore()
        store.write_value(["parent", "a"], 1)
        store.write_value(["parent", "b"], 2)
        store.write_value(["parent", "c"], 3)
        assert store.read_value(["parent", "a"]) == 1
        assert store.read_value(["parent", "b"]) == 2
        assert store.read_value(["parent", "c"]) == 3


# ==================== CellRef Dereferencing During Traversal ====================


class TestStoreCellRefTraversal:
    """Tests for CellRef dereferencing during path traversal in Store."""

    def test_read_through_cellref_intermediate(self):
        """If an intermediate cell's value is a CellRef, traversal follows it."""
        store = BareStore()
        # Create target: data.x = 42
        data_cell = Cell()
        data_cell.children["x"] = Cell(value=42)
        store.root["data"] = data_cell

        # Create ref pointing to data_cell
        store.root["ref"] = Cell(value=CellRef(cell=data_cell))

        # Reading ref.x should follow ref -> data_cell, then access x
        assert store.read_value(["ref", "x"]) == 42

    def test_write_through_cellref_intermediate(self):
        """Writing through an intermediate CellRef stores in the target's children."""
        store = BareStore()
        data_cell = Cell()
        store.root["data"] = data_cell

        # ref -> data_cell
        store.root["ref"] = Cell(value=CellRef(cell=data_cell))

        # Writing ref.y should follow ref -> data_cell, then write y
        store.write_value(["ref", "y"], 99)
        assert data_cell.children["y"].value == 99
