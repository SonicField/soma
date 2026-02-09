# Investigation: C Lexer/Parser Reimplementation

**Status**: Complete - Terminal Goal Achieved
**Started**: 30-01-2026
**Completed**: 30-01-2026
**Hypothesis**: The soma lexer and parser can be isolated and reimplemented in C as Python extension modules without changing the VM or any other component.

**Falsification criteria**:
1. Tight coupling to Python-specific features that don't translate to C
2. Interfaces (token stream, AST) not cleanly defined for drop-in replacement
3. Tests depend on implementation details rather than public interface

## Terminal Goal

Rewrite lexer and parser as pure C Python extension modules, passing all existing tests, with cross-platform builds (mac/windows/linux), and document the work using soma itself.

## Experiment Log

### Experiment 1: Interface Isolation Check (Supervisor)
**Result**: PASS - Lexer has clean `lex()` function, parser has clean `parse()` function returning dicts.

### Experiment 2: VM AST Consumption (Worker)
**Result**: PASS - VM has `_dict_to_ast()` function. C parser producing dicts would be drop-in replacement.
**Key finding**: Dict interface is already a first-class code path in the VM.

### Experiment 3: Test Interface Check (Worker)
**Result**: PASS - All tests exercise public interfaces only. No implementation details tested.
**Key finding**: test_lexer tests `lex()` function, test_parser tests `parse()` returning dict ASTs. Integration tests are end-to-end and implementation-agnostic.

## Verdict

**Result**: Failed to falsify
**Confidence**: High

**Key evidence**:
1. Lexer/parser have clean public interfaces (`lex()`, `parse()`)
2. VM has `_dict_to_ast()` - C parser can output dicts, not Python objects
3. All tests exercise public interfaces only - implementation-agnostic
4. No hidden couplings - extensions don't import lexer/parser

**Implications**:
- C reimplementation is feasible
- Dict AST output is the preferred path (already tested)
- No changes needed to VM, extensions, or tests
- Ready for implementation phase

---

## Post-Investigation Notes (Implementation Phase)

**Transition**: 30-01-2026

Investigation verified *code* feasibility but missed *environment* feasibility. Implementation revealed:

1. **Phase 0 required**: Build environment must be established before implementation
   - Built Python 3.14 from source (`~/local/cpython/python-3.14-install/`)
   - Created venv (`~/local/soma/.venv`)
   - Installed setuptools via proxy

2. **Technical debt created and corrected**:
   - Initial skeleton used distutils fallback (deprecated) against system Python 3.9
   - Worker prompt updated with "Professionals do not work around problems" principle
   - Skeleton rebuilt against Python 3.14 venv ✓ (worker-rebuild-skeleton)

3. **AI Teams learnings**:
   - Workers correctly escalate blockers after prompt update
   - pty-session required for network operations (git, pip)
   - Proxy required for pip: `HTTP_PROXY=http://fwdproxy:8080`

**Tracking**: Implementation progress now in `.epistemic/supervisor.md`
