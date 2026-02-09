"""
Isolated unit tests for Register path operations.

These tests exercise the exact semantics of Register including path validation,
CellRef dereferencing, context-passing, and auto-vivification. They serve as the
correctness contract for porting Register to Rust.
"""

import pytest

from soma.vm import (
    Cell,
    CellRef,
    Register,
    Void,
    Nil,
    VoidSingleton,
    RuntimeError as VMRuntimeError,
)


# ==================== Path Validation Tests ====================


class TestRegisterPathValidation:
    """Tests for Register path validation rules."""

    def test_first_component_must_be_underscore(self):
        """Paths must start with '_'."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Register paths must start with '_'"):
            reg.read_value(["foo"])

    def test_rejects_underscore_root(self):
        """Paths starting with '_root' are rejected (malformed)."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Invalid Register path '_root'"):
            reg.read_value(["_root"])

    def test_rejects_underscore_temp(self):
        """Paths starting with '_temp' are rejected (malformed)."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Invalid Register path '_temp'"):
            reg.read_value(["_temp"])

    def test_rejects_other_underscore_prefixed(self):
        """Paths starting with '_x' (not exactly '_') are rejected."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Invalid Register path '_x'"):
            reg.read_value(["_x"])

    def test_empty_path_raises(self):
        """Empty paths are rejected."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Empty Register path"):
            reg.read_value([])

    def test_valid_underscore_path(self):
        """Path ['_'] is valid."""
        reg = Register()
        reg.write_value(["_"], 42)
        assert reg.read_value(["_"]) == 42

    def test_valid_underscore_child_path(self):
        """Path ['_', 'x'] is valid."""
        reg = Register()
        reg.write_value(["_", "x"], 42)
        assert reg.read_value(["_", "x"]) == 42

    def test_validation_on_write_value(self):
        """write_value also validates paths."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Register paths must start with '_'"):
            reg.write_value(["foo"], 42)

    def test_validation_on_read_ref(self):
        """read_ref also validates paths."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Register paths must start with '_'"):
            reg.read_ref(["foo"])

    def test_validation_on_write_ref(self):
        """write_ref also validates paths."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Register paths must start with '_'"):
            reg.write_ref(["foo"], 42)


# ==================== read_value Tests ====================


class TestRegisterReadValue:
    """Tests for Register.read_value semantics."""

    def test_read_existing_value(self):
        """Reading an existing path returns its value."""
        reg = Register()
        reg.write_value(["_", "x"], 42)
        assert reg.read_value(["_", "x"]) == 42

    def test_read_nonexistent_raises(self):
        """Reading a non-existent path raises RuntimeError."""
        reg = Register()
        with pytest.raises(VMRuntimeError, match="Undefined Register path"):
            reg.read_value(["_", "nonexistent"])

    def test_read_auto_vivified_returns_void(self):
        """Reading an auto-vivified intermediate cell returns Void."""
        reg = Register()
        reg.write_value(["_", "a", "b", "c"], 99)
        assert reg.read_value(["_", "a"]) is Void
        assert reg.read_value(["_", "a", "b"]) is Void
        assert reg.read_value(["_", "a", "b", "c"]) == 99

    def test_read_root(self):
        """Reading ['_'] returns the root cell's value."""
        reg = Register()
        reg.write_value(["_"], "root-val")
        assert reg.read_value(["_"]) == "root-val"

    def test_read_root_default_is_void(self):
        """The root cell is auto-vivified with Void when first accessed via write then read."""
        reg = Register()
        reg.write_value(["_", "x"], 1)
        assert reg.read_value(["_"]) is Void


# ==================== write_value Tests ====================


class TestRegisterWriteValue:
    """Tests for Register.write_value semantics."""

    def test_write_creates_cell(self):
        """Writing to a new path creates the cell."""
        reg = Register()
        reg.write_value(["_", "x"], 42)
        assert reg.read_value(["_", "x"]) == 42

    def test_write_overwrites(self):
        """Writing to an existing path overwrites the value."""
        reg = Register()
        reg.write_value(["_", "x"], 1)
        reg.write_value(["_", "x"], 2)
        assert reg.read_value(["_", "x"]) == 2

    def test_write_nested_path(self):
        """Writing to a nested path auto-vivifies intermediate cells."""
        reg = Register()
        reg.write_value(["_", "a", "b", "c"], "deep")
        assert reg.read_value(["_", "a", "b", "c"]) == "deep"

    def test_write_through_cellref(self):
        """If a cell's value is a CellRef, writing a non-CellRef writes through."""
        reg = Register()
        target = Cell(value="original")
        # Manually set up a CellRef at _.ref
        reg.write_value(["_", "ref"], CellRef(cell=target))
        reg.write_value(["_", "ref"], "updated")
        assert target.value == "updated"

    def test_write_cellref_replaces_existing(self):
        """Writing a CellRef replaces an existing CellRef."""
        reg = Register()
        target1 = Cell(value="first")
        target2 = Cell(value="second")
        reg.write_value(["_", "ref"], CellRef(cell=target1))
        reg.write_value(["_", "ref"], CellRef(cell=target2))

        ref_val = reg._get_cell(["_", "ref"]).value
        assert isinstance(ref_val, CellRef)
        assert ref_val.cell is target2
        assert target1.value == "first"


# ==================== read_ref Tests ====================


class TestRegisterReadRef:
    """Tests for Register.read_ref semantics."""

    def test_returns_cellref(self):
        """read_ref returns a CellRef to the cell at the path."""
        reg = Register()
        reg.write_value(["_", "x"], 42)
        ref = reg.read_ref(["_", "x"])
        assert isinstance(ref, CellRef)
        assert ref.cell.value == 42

    def test_auto_vivifies(self):
        """read_ref auto-vivifies the path if it doesn't exist."""
        reg = Register()
        ref = reg.read_ref(["_", "new", "path"])
        assert isinstance(ref, CellRef)
        assert ref.cell.value is Void

    def test_root_ref(self):
        """read_ref on ['_'] returns a ref to the root cell."""
        reg = Register()
        ref = reg.read_ref(["_"])
        assert isinstance(ref, CellRef)
        assert ref.cell.value is Void


# ==================== write_ref Tests ====================


class TestRegisterWriteRef:
    """Tests for Register.write_ref semantics."""

    def test_replaces_cell(self):
        """write_ref replaces the entire cell (value and children)."""
        reg = Register()
        reg.write_value(["_", "x"], 42)
        # Add a child to verify it gets cleared
        cell = reg._get_cell(["_", "x"])
        cell.children["child"] = Cell(value="should be gone")

        reg.write_ref(["_", "x"], "new-value")
        assert reg.read_value(["_", "x"]) == "new-value"
        updated_cell = reg._get_cell(["_", "x"])
        assert updated_cell.children == {}

    def test_writing_void_deletes(self):
        """write_ref with Void deletes the cell."""
        reg = Register()
        reg.write_value(["_", "x"], 42)
        reg.write_ref(["_", "x"], Void)
        with pytest.raises(VMRuntimeError, match="Undefined Register path"):
            reg.read_value(["_", "x"])


# ==================== _resolve_register_root Tests ====================


class TestResolveRegisterRoot:
    """Tests for Register._resolve_register_root."""

    def test_basic_root_access(self):
        """_resolve_register_root returns children dict of root cell."""
        reg = Register()
        reg.write_value(["_", "x"], 1)
        children = reg._resolve_register_root(["_", "x"], auto_vivify=False)
        assert children is not None
        assert "x" in children

    def test_cellref_at_root_follows(self):
        """If root has a CellRef value, _resolve_register_root follows it."""
        reg = Register()
        target = Cell()
        target.children["y"] = Cell(value=77)

        # Set root's value to a CellRef pointing to target
        reg.root["_"] = Cell(value=CellRef(cell=target))

        children = reg._resolve_register_root(["_", "y"], auto_vivify=False)
        assert children is not None
        assert "y" in children
        assert children["y"].value == 77

    def test_auto_vivify_root(self):
        """_resolve_register_root auto-vivifies root when needed."""
        reg = Register()
        assert "_" not in reg.root
        children = reg._resolve_register_root(["_", "x"], auto_vivify=True)
        assert children is not None
        assert "_" in reg.root

    def test_no_auto_vivify_returns_none(self):
        """_resolve_register_root returns None if root doesn't exist and auto_vivify=False."""
        reg = Register()
        result = reg._resolve_register_root(["_", "x"], auto_vivify=False)
        assert result is None


# ==================== _get_cell Traversal Tests ====================


class TestRegisterGetCell:
    """Tests for Register._get_cell with CellRef dereferencing."""

    def test_cellref_dereferencing_during_traversal(self):
        """If an intermediate cell's value is a CellRef, _get_cell follows it."""
        reg = Register()
        # Set up: _.mid -> CellRef(target), target has child "leaf"
        target = Cell()
        target.children["leaf"] = Cell(value="found")

        reg.root["_"] = Cell()
        root_children = reg.root["_"].children
        root_children["mid"] = Cell(value=CellRef(cell=target))

        cell = reg._get_cell(["_", "mid", "leaf"])
        assert cell is not None
        assert cell.value == "found"


# ==================== _get_or_create_cell Traversal Tests ====================


class TestRegisterGetOrCreateCell:
    """Tests for Register._get_or_create_cell with CellRef dereferencing."""

    def test_auto_vivification_with_cellref(self):
        """_get_or_create_cell follows CellRef during auto-vivification."""
        reg = Register()
        target = Cell()

        reg.root["_"] = Cell()
        reg.root["_"].children["mid"] = Cell(value=CellRef(cell=target))

        cell = reg._get_or_create_cell(["_", "mid", "new_child"])
        assert cell is not None
        assert cell.value is Void
        # The new child was created under the target (followed CellRef)
        assert "new_child" in target.children


# ==================== Context-Passing Pattern Tests ====================


class TestRegisterContextPassing:
    """Tests for the context-passing pattern using CellRefs between Registers."""

    def test_full_context_passing(self):
        """
        Context-passing pattern:
        1. Create Register A, write values to _.x, _.y
        2. Get CellRef to A's root: read_ref(["_"])
        3. Create Register B, write the CellRef as B's root value: write_value(["_"], cellref)
        4. Read _.x from Register B — should see A's value (CellRef followed)
        5. Write _.z through Register B — should appear in A's children
        """
        # Step 1: Create Register A with values
        reg_a = Register()
        reg_a.write_value(["_", "x"], 10)
        reg_a.write_value(["_", "y"], 20)

        # Step 2: Get CellRef to A's root
        root_ref = reg_a.read_ref(["_"])
        assert isinstance(root_ref, CellRef)

        # Step 3: Create Register B, store CellRef as root value
        reg_b = Register()
        reg_b.write_value(["_"], root_ref)

        # Step 4: Read _.x from B — should see A's value
        assert reg_b.read_value(["_", "x"]) == 10
        assert reg_b.read_value(["_", "y"]) == 20

        # Step 5: Write _.z through B — should appear in A's children
        reg_b.write_value(["_", "z"], 30)
        assert reg_a.read_value(["_", "z"]) == 30

    def test_context_passing_read_root_follows_cellref(self):
        """Reading ['_'] from B returns the value of A's root (follows CellRef)."""
        reg_a = Register()
        reg_a.write_value(["_"], "a-root-value")

        root_ref = reg_a.read_ref(["_"])
        reg_b = Register()
        reg_b.write_value(["_"], root_ref)

        # Reading ["_"] from B: the root cell has a CellRef, _get_cell follows it
        # and returns A's root cell. That cell's value is "a-root-value".
        assert reg_b.read_value(["_"]) == "a-root-value"

    def test_context_passing_mutations_visible_bidirectionally(self):
        """Mutations through B are visible through A, and vice versa."""
        reg_a = Register()
        reg_a.write_value(["_", "shared"], "initial")

        root_ref = reg_a.read_ref(["_"])
        reg_b = Register()
        reg_b.write_value(["_"], root_ref)

        # Mutate through B
        reg_b.write_value(["_", "shared"], "from-b")
        assert reg_a.read_value(["_", "shared"]) == "from-b"

        # Mutate through A
        reg_a.write_value(["_", "shared"], "from-a")
        assert reg_b.read_value(["_", "shared"]) == "from-a"

    def test_context_passing_read_ref_through_b(self):
        """read_ref through B returns a ref to a cell in A's graph."""
        reg_a = Register()
        reg_a.write_value(["_", "data"], 42)

        root_ref = reg_a.read_ref(["_"])
        reg_b = Register()
        reg_b.write_value(["_"], root_ref)

        ref = reg_b.read_ref(["_", "data"])
        assert isinstance(ref, CellRef)
        assert ref.cell.value == 42
        # Verify it's the same cell as in A
        assert ref.cell is reg_a._get_cell(["_", "data"])


# ==================== Write-Through CellRef During Traversal ====================


class TestRegisterCellRefTraversal:
    """Tests for CellRef dereferencing during path traversal in Register."""

    def test_intermediate_cellref_followed_on_read(self):
        """If an intermediate cell has a CellRef value, read traversal follows it."""
        reg = Register()
        # Set up: _.mid points to a target cell, target has child "deep"
        target = Cell()
        target.children["deep"] = Cell(value="target-value")

        reg.write_value(["_", "mid"], CellRef(cell=target))

        assert reg.read_value(["_", "mid", "deep"]) == "target-value"

    def test_intermediate_cellref_followed_on_write(self):
        """If an intermediate cell has a CellRef value, write traversal follows it."""
        reg = Register()
        target = Cell()
        reg.write_value(["_", "mid"], CellRef(cell=target))

        reg.write_value(["_", "mid", "new_child"], 55)
        assert target.children["new_child"].value == 55

    def test_chained_cellref_traversal(self):
        """CellRef dereferencing works at multiple levels of traversal."""
        reg = Register()

        # level_2 has a child "val"
        level_2 = Cell()
        level_2.children["val"] = Cell(value="bottom")

        # level_1 -> CellRef(level_2)
        level_1 = Cell(value=CellRef(cell=level_2))

        # _.top -> CellRef(level_1)
        top_target = Cell()
        top_target.children["mid"] = level_1
        reg.root["_"] = Cell()
        reg.root["_"].children["top"] = Cell(value=CellRef(cell=top_target))

        # _.top.mid.val should follow: top->CellRef(top_target)->children["mid"]
        # then mid->CellRef(level_2)->children["val"]
        assert reg.read_value(["_", "top", "mid", "val"]) == "bottom"


# ==================== Nested Path Tests ====================


class TestRegisterNestedPaths:
    """Tests for nested path operations in Register."""

    def test_deep_nested_path(self):
        """Writing and reading deep nested paths works correctly."""
        reg = Register()
        reg.write_value(["_", "a", "b", "c"], "deep")
        assert reg.read_value(["_", "a", "b", "c"]) == "deep"

    def test_single_component_after_root(self):
        """Path ['_', 'x'] works correctly."""
        reg = Register()
        reg.write_value(["_", "solo"], "alone")
        assert reg.read_value(["_", "solo"]) == "alone"

    def test_multiple_siblings(self):
        """Multiple paths sharing a prefix coexist correctly."""
        reg = Register()
        reg.write_value(["_", "parent", "a"], 1)
        reg.write_value(["_", "parent", "b"], 2)
        reg.write_value(["_", "parent", "c"], 3)
        assert reg.read_value(["_", "parent", "a"]) == 1
        assert reg.read_value(["_", "parent", "b"]) == 2
        assert reg.read_value(["_", "parent", "c"]) == 3
