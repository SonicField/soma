"""
Isolated unit tests for Cell, CellRef, and Singletons.

These tests exercise the exact semantics of Cell and CellRef in isolation,
without going through the VM. They serve as the correctness contract for
porting these types to Rust.
"""

import pytest

from soma.vm import (
    Cell,
    CellRef,
    Void,
    Nil,
    True_,
    False_,
    VoidSingleton,
    NilSingleton,
    TrueSingleton,
    FalseSingleton,
    Block,
)


# ==================== Cell Tests ====================


class TestCellConstruction:
    """Tests for Cell construction and default values."""

    def test_default_value_is_void(self):
        """A Cell created with no arguments has Void as its value."""
        cell = Cell()
        assert cell.value is Void

    def test_explicit_int_value(self):
        """A Cell can be constructed with an integer value."""
        cell = Cell(value=42)
        assert cell.value == 42

    def test_explicit_string_value(self):
        """A Cell can be constructed with a string value."""
        cell = Cell(value="hello")
        assert cell.value == "hello"

    def test_explicit_nil_value(self):
        """A Cell can be constructed with Nil as its value."""
        cell = Cell(value=Nil)
        assert cell.value is Nil

    def test_explicit_void_value_via_default(self):
        """A Cell constructed with no value defaults to Void."""
        cell = Cell()
        assert cell.value is Void

    def test_explicit_block_value(self):
        """A Cell can be constructed with a Block as its value."""
        block = Block(body=[])
        cell = Cell(value=block)
        assert cell.value is block

    def test_explicit_cellref_value(self):
        """A Cell can hold a CellRef as its value."""
        target = Cell(value=99)
        ref = CellRef(cell=target)
        cell = Cell(value=ref)
        assert cell.value is ref
        assert cell.value.cell is target


class TestCellValueReadWrite:
    """Tests for reading and writing the Cell value attribute."""

    def test_read_value(self):
        """Cell.value is readable."""
        cell = Cell(value=10)
        assert cell.value == 10

    def test_write_value(self):
        """Cell.value is writable."""
        cell = Cell(value=10)
        cell.value = 20
        assert cell.value == 20

    def test_value_replacement(self):
        """Writing to Cell.value replaces the previous value entirely."""
        cell = Cell(value="first")
        cell.value = "second"
        assert cell.value == "second"

    def test_value_replacement_type_change(self):
        """Cell.value can change from one type to another."""
        cell = Cell(value=42)
        cell.value = "now a string"
        assert cell.value == "now a string"

    def test_value_replacement_to_void(self):
        """Cell.value can be set back to Void."""
        cell = Cell(value=42)
        cell.value = Void
        assert cell.value is Void

    def test_value_replacement_to_nil(self):
        """Cell.value can be set to Nil."""
        cell = Cell(value=42)
        cell.value = Nil
        assert cell.value is Nil


class TestCellChildren:
    """Tests for Cell.children dictionary."""

    def test_children_starts_empty(self):
        """A newly constructed Cell has no children."""
        cell = Cell()
        assert cell.children == {}
        assert len(cell.children) == 0

    def test_add_child(self):
        """Children can be added to a Cell."""
        parent = Cell()
        child = Cell(value=42)
        parent.children["x"] = child
        assert "x" in parent.children
        assert parent.children["x"] is child

    def test_read_child(self):
        """Children can be read back from a Cell."""
        parent = Cell()
        child = Cell(value="hello")
        parent.children["greeting"] = child
        assert parent.children["greeting"].value == "hello"

    def test_multiple_children(self):
        """A Cell can have multiple children."""
        parent = Cell()
        parent.children["a"] = Cell(value=1)
        parent.children["b"] = Cell(value=2)
        parent.children["c"] = Cell(value=3)
        assert len(parent.children) == 3
        assert parent.children["a"].value == 1
        assert parent.children["b"].value == 2
        assert parent.children["c"].value == 3

    def test_children_are_cells(self):
        """Children in the dict are Cell instances."""
        parent = Cell()
        child = Cell(value=42)
        parent.children["x"] = child
        assert isinstance(parent.children["x"], Cell)

    def test_nested_children(self):
        """Children can themselves have children, forming a hierarchy."""
        root = Cell()
        mid = Cell()
        leaf = Cell(value="deep")
        root.children["mid"] = mid
        mid.children["leaf"] = leaf
        assert root.children["mid"].children["leaf"].value == "deep"

    def test_cell_with_value_and_children(self):
        """A Cell can hold both a value AND children simultaneously."""
        cell = Cell(value="parent-value")
        cell.children["child"] = Cell(value="child-value")
        assert cell.value == "parent-value"
        assert cell.children["child"].value == "child-value"

    def test_children_independent_of_value(self):
        """Changing the value does not affect children, and vice versa."""
        cell = Cell(value="original")
        cell.children["x"] = Cell(value=1)

        # Change value — children unaffected
        cell.value = "changed"
        assert cell.children["x"].value == 1

        # Change children — value unaffected
        cell.children["y"] = Cell(value=2)
        assert cell.value == "changed"


# ==================== CellRef Tests ====================


class TestCellRefConstruction:
    """Tests for CellRef construction."""

    def test_wraps_cell(self):
        """A CellRef wraps a Cell."""
        cell = Cell(value=42)
        ref = CellRef(cell=cell)
        assert ref.cell is cell

    def test_cell_attribute(self):
        """CellRef.cell returns the wrapped Cell."""
        cell = Cell(value="hello")
        ref = CellRef(cell=cell)
        assert ref.cell.value == "hello"


class TestCellRefWriteThrough:
    """Tests for CellRef write-through semantics."""

    def test_modify_through_ref(self):
        """Modifying CellRef.cell.value modifies the original Cell."""
        cell = Cell(value=1)
        ref = CellRef(cell=cell)
        ref.cell.value = 2
        assert cell.value == 2

    def test_original_sees_mutation(self):
        """The original Cell sees mutations made through a CellRef."""
        cell = Cell(value="before")
        ref = CellRef(cell=cell)
        ref.cell.value = "after"
        assert cell.value == "after"


class TestCellRefChildren:
    """Tests for CellRef access to children."""

    def test_children_accessible_through_ref(self):
        """Children of the wrapped Cell are accessible through CellRef."""
        cell = Cell()
        cell.children["x"] = Cell(value=10)
        ref = CellRef(cell=cell)
        assert ref.cell.children["x"].value == 10

    def test_add_child_through_ref(self):
        """Children added through CellRef appear on the original Cell."""
        cell = Cell()
        ref = CellRef(cell=cell)
        ref.cell.children["y"] = Cell(value=20)
        assert cell.children["y"].value == 20


class TestCellRefIdentity:
    """Tests for CellRef identity semantics."""

    def test_two_refs_same_cell(self):
        """Two CellRefs to the same Cell see the same mutations."""
        cell = Cell(value=0)
        ref1 = CellRef(cell=cell)
        ref2 = CellRef(cell=cell)

        ref1.cell.value = 42
        assert ref2.cell.value == 42

    def test_two_refs_same_underlying_cell(self):
        """Both refs point to the same underlying Cell object."""
        cell = Cell(value="shared")
        ref1 = CellRef(cell=cell)
        ref2 = CellRef(cell=cell)
        assert ref1.cell is ref2.cell

    def test_mutation_through_either_ref_visible(self):
        """A child added through ref1 is visible through ref2."""
        cell = Cell()
        ref1 = CellRef(cell=cell)
        ref2 = CellRef(cell=cell)

        ref1.cell.children["k"] = Cell(value="shared-child")
        assert ref2.cell.children["k"].value == "shared-child"


class TestCellRefNested:
    """Tests for nested CellRef (CellRef whose Cell's value is a CellRef)."""

    def test_nested_cellref(self):
        """A Cell can hold a CellRef whose target Cell's value is also a CellRef."""
        inner_cell = Cell(value=100)
        inner_ref = CellRef(cell=inner_cell)
        outer_cell = Cell(value=inner_ref)
        outer_ref = CellRef(cell=outer_cell)

        # outer_ref -> outer_cell -> inner_ref -> inner_cell
        assert isinstance(outer_ref.cell.value, CellRef)
        assert outer_ref.cell.value.cell.value == 100

    def test_nested_cellref_write_through(self):
        """Writes through nested CellRef chain reach the innermost Cell."""
        inner_cell = Cell(value="deep")
        inner_ref = CellRef(cell=inner_cell)
        outer_cell = Cell(value=inner_ref)

        # Write through the chain
        outer_cell.value.cell.value = "modified-deep"
        assert inner_cell.value == "modified-deep"


# ==================== Singleton Tests ====================


class TestVoidSingleton:
    """Tests for Void singleton."""

    def test_void_is_singleton(self):
        """Void is Void — same identity."""
        assert Void is Void

    def test_void_instances_identical(self):
        """Multiple VoidSingleton() calls return the same object."""
        a = VoidSingleton()
        b = VoidSingleton()
        assert a is b

    def test_isinstance_check(self):
        """isinstance works correctly for VoidSingleton."""
        assert isinstance(Void, VoidSingleton)


class TestNilSingleton:
    """Tests for Nil singleton."""

    def test_nil_is_singleton(self):
        """Nil is Nil — same identity."""
        assert Nil is Nil

    def test_nil_instances_identical(self):
        """Multiple NilSingleton() calls return the same object."""
        a = NilSingleton()
        b = NilSingleton()
        assert a is b

    def test_isinstance_check(self):
        """isinstance works correctly for NilSingleton."""
        assert isinstance(Nil, NilSingleton)


class TestTrueSingleton:
    """Tests for True_ singleton."""

    def test_true_is_singleton(self):
        """True_ is True_ — same identity."""
        assert True_ is True_

    def test_true_instances_identical(self):
        """Multiple TrueSingleton() calls return the same object."""
        a = TrueSingleton()
        b = TrueSingleton()
        assert a is b

    def test_isinstance_check(self):
        """isinstance works correctly for TrueSingleton."""
        assert isinstance(True_, TrueSingleton)


class TestFalseSingleton:
    """Tests for False_ singleton."""

    def test_false_is_singleton(self):
        """False_ is False_ — same identity."""
        assert False_ is False_

    def test_false_instances_identical(self):
        """Multiple FalseSingleton() calls return the same object."""
        a = FalseSingleton()
        b = FalseSingleton()
        assert a is b

    def test_isinstance_check(self):
        """isinstance works correctly for FalseSingleton."""
        assert isinstance(False_, FalseSingleton)


class TestSingletonDistinctness:
    """Tests that singletons are distinct from each other."""

    def test_void_is_not_nil(self):
        """Void and Nil are distinct singletons."""
        assert Void is not Nil

    def test_void_is_not_true(self):
        """Void and True_ are distinct."""
        assert Void is not True_

    def test_void_is_not_false(self):
        """Void and False_ are distinct."""
        assert Void is not False_

    def test_nil_is_not_true(self):
        """Nil and True_ are distinct."""
        assert Nil is not True_

    def test_nil_is_not_false(self):
        """Nil and False_ are distinct."""
        assert Nil is not False_

    def test_true_is_not_false(self):
        """True_ and False_ are distinct."""
        assert True_ is not False_

    def test_isinstance_exclusive(self):
        """Each singleton is only an instance of its own type."""
        assert not isinstance(Void, NilSingleton)
        assert not isinstance(Void, TrueSingleton)
        assert not isinstance(Void, FalseSingleton)
        assert not isinstance(Nil, VoidSingleton)
        assert not isinstance(Nil, TrueSingleton)
        assert not isinstance(Nil, FalseSingleton)
        assert not isinstance(True_, VoidSingleton)
        assert not isinstance(True_, NilSingleton)
        assert not isinstance(True_, FalseSingleton)
        assert not isinstance(False_, VoidSingleton)
        assert not isinstance(False_, NilSingleton)
        assert not isinstance(False_, TrueSingleton)
