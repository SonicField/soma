# Progress: CVMBase — Move VM Fields to C Struct (Phase 3)

## Date: 10-02-2026

## Status: HYPOTHESIS CONFIRMED — 2.04x speedup vs Python, 6.9% improvement over Phase 2

## Changes Made

### New Files
- `soma_c_vm/cvmbase.h` — CVMBaseObject struct, accessor/setter macros, type check macro
- `soma_c_vm/cvmbase.c` — tp_members (T_OBJECT_EX), init, dealloc, traverse, clear, type object

### Modified Files
- `soma_c_vm/block.c` — Removed interned strings (`str_al`, `str_store`, `str_register`, `str_current_block`, `ensure_interned_strings()`). Replaced all `PyObject_GetAttr`/`SetAttr` with direct struct access via CVMBase macros. Added `CVMBase_Check` assertions and type checks.
- `soma_c_vm/module.c` — Added `#include "cvmbase.h"`, `CVMBase_Init(module)` call after Store_Init and Register_Init.
- `setup.py` — Added `soma_c_vm/cvmbase.c` to sources.
- `soma/vm.py` — Added `CVMBase as _CVMBase` to C backend import. Added `_VM_BASE` conditional (`CVMBase` for C, `object` for others). Changed `class VM:` → `class VM(_VM_BASE):`. Split `__init__` for C vs non-C paths.

## Test Results

### Build
- Clean build with no warnings from CVMBase code (only pre-existing m_slots warning in module.c).

### Correctness
- `SOMA_BACKEND=c`: 432/432 SOMA tests passed
- `SOMA_BACKEND=python`: 432/432 SOMA tests passed
- `SOMA_BACKEND=rust`: Not available (soma_rust not built for 314td ABI) — expected, not a regression

### Smoke Tests
- CVMBase object creation and attribute access verified
- VM inheritance from CVMBase verified (`isinstance(vm, CVMBase)` → True)
- Python backend correctly uses `object` as base (`_VM_BASE is object`)
- Program execution: arithmetic, blocks (register save/restore), choose all pass

## Benchmark Results (optimised build, Python 3.14.0, ABI cpython-314, PGO)

Using `~/local/soma/.venv/bin/python3` (based on `python-3.14-install`).

| Backend | Median total (N=100, 5 runs) | CV | Speedup vs Python |
|---------|------------------------------|-----|-------------------|
| Python  | 6.33s                        | 0.9% | 1.00x            |
| C Phase 2 (previous) | 3.34s            | —   | 1.90x            |
| **C Phase 3 (CVMBase)** | **3.11s**      | 1.4% | **2.04x**       |

**Phase 3 vs Phase 2**: 0.23s improvement (6.9%). Below the estimated 0.3–0.7s but outside noise.

**Falsifier result**: The plan's falsifier was "benchmark does not improve over Phase 2 (3.40s)". Phase 3 median is 3.11s. **Falsifier falsified — hypothesis confirmed.**

### Debug build numbers (for reference only)

| Backend | Median total (N=100, 5 runs) | Speedup vs Python |
|---------|------------------------------|-------------------|
| Python  | 31.70s                       | 1.00x             |
| C (Phase 3) | 19.81s                  | 1.60x             |

**Note**: These are on a debug build (`--with-pydebug`, free-threading). **The plan's falsifier has not been tested.** The 1.60x figure only shows relative improvement within the debug build; it cannot be compared to the Phase 2 absolute numbers.

## Remaining Work

1. **Pre-existing issue**: Cell ResourceWarning ("Object of type soma_c_vm.Cell is not untracked before destruction") — unrelated to CVMBase, present in debug builds.

## ASan Results

Built with `-fsanitize=address -fno-omit-frame-pointer` (static libasan), tested under debug Python 3.14td.

- 432/432 tests passed with `ASAN_OPTIONS="detect_leaks=0"`
- Zero ASan violations (no heap-buffer-overflow, use-after-free, double-free)
- Targeted exercise of block execution paths (register save/restore, nested blocks) — clean

## Design Verification

| Claim | Verified? | How |
|-------|-----------|-----|
| tp_members exposes fields correctly | Yes | `vm.al`, `vm.store`, `vm.register`, `vm.current_block`, `vm.loaded_extensions` all accessible |
| `register_obj` struct → `register` Python name | Yes | `vm.register` works, reads/writes the struct field |
| CVMBase subclassable | Yes | `class VM(CVMBase)` works, all tests pass |
| GC traversal correct | Yes | No GC-related crashes in 432 tests |
| Python backend unaffected | Yes | `_VM_BASE is object`, 432/432 tests pass |
| Block execution uses direct struct access | Yes | C code uses `cvm->register_obj` and `CVMBase_SET_REGISTER`, no `PyObject_GetAttr` calls |
