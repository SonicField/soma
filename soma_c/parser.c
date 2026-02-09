#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <stdlib.h>
#include <string.h>
#include "parser.h"
#include "lexer.h"
#include "token.h"
#include "token_kind.h"
#include "error.h"

/* ==================== Parser State ==================== */

typedef struct {
    PyObject* tokens;       /* List of Token objects from lexer */
    Py_ssize_t current;     /* Current token index */
    Py_ssize_t length;      /* Total number of tokens */
} ParserState;

/* ==================== Forward Declarations ==================== */

static PyObject* parse_statement(ParserState* state);

/* ==================== Helper Functions ==================== */

/*
 * Get the current token without consuming it.
 * Returns a borrowed reference.
 */
static TokenObject* peek(ParserState* state) {
    return (TokenObject*)PyList_GET_ITEM(state->tokens, state->current);
}

/*
 * Check if we're at the EOF token.
 */
static int is_at_end(ParserState* state) {
    TokenObject* token = peek(state);
    return token->kind == TOKEN_EOF;
}

/*
 * Check if the current token is of the given kind.
 */
static int check(ParserState* state, TokenKindValue kind) {
    TokenObject* token = peek(state);
    return token->kind == kind;
}

/*
 * Consume and return the current token, advancing to the next.
 * Returns a borrowed reference.
 */
static TokenObject* advance(ParserState* state) {
    TokenObject* token = peek(state);
    if (!is_at_end(state)) {
        state->current++;
    }
    return token;
}

/* ==================== Location Helper ==================== */

/*
 * Create a location dict from a token.
 * Returns a new reference.
 */
static PyObject* make_location(TokenObject* token, Py_ssize_t length) {
    PyObject* loc = PyDict_New();
    if (!loc) return NULL;

    PyObject* line = PyLong_FromSsize_t(token->line);
    if (!line) { Py_DECREF(loc); return NULL; }
    if (PyDict_SetItemString(loc, "line", line) < 0) {
        Py_DECREF(line); Py_DECREF(loc); return NULL;
    }
    Py_DECREF(line);

    PyObject* column = PyLong_FromSsize_t(token->col);
    if (!column) { Py_DECREF(loc); return NULL; }
    if (PyDict_SetItemString(loc, "column", column) < 0) {
        Py_DECREF(column); Py_DECREF(loc); return NULL;
    }
    Py_DECREF(column);

    PyObject* len_obj = PyLong_FromSsize_t(length);
    if (!len_obj) { Py_DECREF(loc); return NULL; }
    if (PyDict_SetItemString(loc, "length", len_obj) < 0) {
        Py_DECREF(len_obj); Py_DECREF(loc); return NULL;
    }
    Py_DECREF(len_obj);

    return loc;
}

/* ==================== Statement Parsers ==================== */

/*
 * Parse a PATH token into either ValuePath or ReferencePath.
 *
 * The lexer produces PATH tokens containing the entire path string including
 * dots (e.g., "a.b.c" or "a.b."). The parser must:
 * 1. Check if the path ends with . (indicates ReferencePath)
 * 2. Split the path by . to get components
 * 3. Validate register path syntax (_ or _.path, not _path)
 * 4. Return ValuePath or ReferencePath accordingly
 */
static PyObject* parse_path(ParserState* state) {
    TokenObject* token = advance(state);

    const char* value_str = PyUnicode_AsUTF8(token->value);
    if (!value_str) return NULL;

    Py_ssize_t value_len = (Py_ssize_t)strlen(value_str);
    int is_reference = 0;
    const char* path_to_split = value_str;
    char* path_copy = NULL;

    /* Check for trailing dot (indicates ReferencePath) */
    if (value_len > 0 && value_str[value_len - 1] == '.') {
        is_reference = 1;
        /* Make a copy without the trailing dot */
        path_copy = (char*)malloc(value_len);
        if (!path_copy) {
            PyErr_NoMemory();
            return NULL;
        }
        memcpy(path_copy, value_str, value_len - 1);
        path_copy[value_len - 1] = '\0';
        path_to_split = path_copy;
    }

    /* Create the components list */
    PyObject* components = PyList_New(0);
    if (!components) {
        free(path_copy);
        return NULL;
    }

    /* Split by '.' to get components */
    /* We'll iterate through, finding each dot */
    const char* start = path_to_split;
    const char* end;

    while (*start) {
        end = strchr(start, '.');
        if (!end) {
            /* Last component */
            end = start + strlen(start);
        }

        Py_ssize_t comp_len = end - start;

        /* Check for empty component */
        if (comp_len == 0) {
            free(path_copy);
            Py_DECREF(components);
            PyErr_Format(ParseError,
                         "Empty path component in '%s' at line %zd, column %zd",
                         value_str, token->line, token->col);
            return NULL;
        }

        PyObject* comp = PyUnicode_FromStringAndSize(start, comp_len);
        if (!comp) {
            free(path_copy);
            Py_DECREF(components);
            return NULL;
        }

        if (PyList_Append(components, comp) < 0) {
            Py_DECREF(comp);
            free(path_copy);
            Py_DECREF(components);
            return NULL;
        }
        Py_DECREF(comp);

        /* Move past the component and the dot */
        if (*end == '.') {
            start = end + 1;
        } else {
            break;
        }
    }

    free(path_copy);

    /* Validate register paths:
     * If single component starts with _ but is not exactly "_", reject.
     */
    Py_ssize_t num_components = PyList_Size(components);
    if (num_components == 1) {
        PyObject* first_comp = PyList_GET_ITEM(components, 0);
        const char* comp_str = PyUnicode_AsUTF8(first_comp);
        if (!comp_str) {
            Py_DECREF(components);
            return NULL;
        }
        Py_ssize_t comp_str_len = (Py_ssize_t)strlen(comp_str);

        if (comp_str[0] == '_' && comp_str_len > 1) {
            const char* suggestion = comp_str + 1;
            Py_DECREF(components);
            PyErr_Format(ParseError,
                         "Invalid register syntax: '%s'. Register paths must use '_.%s' (with dot), not '%s' (without dot) at line %zd, column %zd",
                         value_str, suggestion, value_str, token->line, token->col);
            return NULL;
        }
    }

    /* Create the path node dict */
    PyObject* node = PyDict_New();
    if (!node) {
        Py_DECREF(components);
        return NULL;
    }

    /* kind: "ValuePath" or "ReferencePath" */
    const char* kind_str = is_reference ? "ReferencePath" : "ValuePath";
    PyObject* kind = PyUnicode_FromString(kind_str);
    if (!kind) {
        Py_DECREF(node);
        Py_DECREF(components);
        return NULL;
    }
    if (PyDict_SetItemString(node, "kind", kind) < 0) {
        Py_DECREF(kind);
        Py_DECREF(node);
        Py_DECREF(components);
        return NULL;
    }
    Py_DECREF(kind);

    /* components: list of strings */
    if (PyDict_SetItemString(node, "components", components) < 0) {
        Py_DECREF(node);
        Py_DECREF(components);
        return NULL;
    }
    Py_DECREF(components);

    /* location */
    PyObject* location = make_location(token, value_len);
    if (!location) {
        Py_DECREF(node);
        return NULL;
    }
    if (PyDict_SetItemString(node, "location", location) < 0) {
        Py_DECREF(location);
        Py_DECREF(node);
        return NULL;
    }
    Py_DECREF(location);

    return node;
}

/*
 * Parse a block { ... } into a BlockNode dict.
 * Blocks contain zero or more statements and can be nested.
 */
static PyObject* parse_block(ParserState* state) {
    TokenObject* lbrace_token = advance(state);  /* Consume LBRACE */

    /* Create the body list */
    PyObject* body = PyList_New(0);
    if (!body) return NULL;

    /* Parse statements until RBRACE is encountered */
    while (!check(state, TOKEN_RBRACE)) {
        if (is_at_end(state)) {
            TokenObject* token = peek(state);
            Py_DECREF(body);
            PyErr_Format(ParseError,
                         "Unclosed block (missing '}') at line %zd, column %zd",
                         token->line, token->col);
            return NULL;
        }

        PyObject* stmt = parse_statement(state);
        if (!stmt) {
            Py_DECREF(body);
            return NULL;
        }

        if (PyList_Append(body, stmt) < 0) {
            Py_DECREF(stmt);
            Py_DECREF(body);
            return NULL;
        }
        Py_DECREF(stmt);
    }

    advance(state);  /* Consume RBRACE */

    /* Create the BlockNode dict */
    PyObject* node = PyDict_New();
    if (!node) {
        Py_DECREF(body);
        return NULL;
    }

    /* kind: "BlockNode" */
    PyObject* kind = PyUnicode_FromString("BlockNode");
    if (!kind) {
        Py_DECREF(node);
        Py_DECREF(body);
        return NULL;
    }
    if (PyDict_SetItemString(node, "kind", kind) < 0) {
        Py_DECREF(kind);
        Py_DECREF(node);
        Py_DECREF(body);
        return NULL;
    }
    Py_DECREF(kind);

    /* body: list of statement dicts */
    if (PyDict_SetItemString(node, "body", body) < 0) {
        Py_DECREF(node);
        Py_DECREF(body);
        return NULL;
    }
    Py_DECREF(body);

    /* location: use lbrace position, length=2 (for now) */
    PyObject* location = make_location(lbrace_token, 2);
    if (!location) {
        Py_DECREF(node);
        return NULL;
    }
    if (PyDict_SetItemString(node, "location", location) < 0) {
        Py_DECREF(location);
        Py_DECREF(node);
        return NULL;
    }
    Py_DECREF(location);

    return node;
}

/*
 * Parse an INT token into an IntNode dict.
 */
static PyObject* parse_int(ParserState* state) {
    TokenObject* token = advance(state);

    /* Parse the value string to an integer */
    const char* value_str = PyUnicode_AsUTF8(token->value);
    if (!value_str) return NULL;

    char* endptr;
    long int_value = strtol(value_str, &endptr, 10);

    /* Create the IntNode dict */
    PyObject* node = PyDict_New();
    if (!node) return NULL;

    /* kind: "IntNode" */
    PyObject* kind = PyUnicode_FromString("IntNode");
    if (!kind) { Py_DECREF(node); return NULL; }
    if (PyDict_SetItemString(node, "kind", kind) < 0) {
        Py_DECREF(kind); Py_DECREF(node); return NULL;
    }
    Py_DECREF(kind);

    /* value: integer */
    PyObject* value = PyLong_FromLong(int_value);
    if (!value) { Py_DECREF(node); return NULL; }
    if (PyDict_SetItemString(node, "value", value) < 0) {
        Py_DECREF(value); Py_DECREF(node); return NULL;
    }
    Py_DECREF(value);

    /* location */
    Py_ssize_t length = PyUnicode_GetLength(token->value);
    PyObject* location = make_location(token, length);
    if (!location) { Py_DECREF(node); return NULL; }
    if (PyDict_SetItemString(node, "location", location) < 0) {
        Py_DECREF(location); Py_DECREF(node); return NULL;
    }
    Py_DECREF(location);

    return node;
}

/*
 * Parse a STRING token into a StringNode dict.
 */
static PyObject* parse_string(ParserState* state) {
    TokenObject* token = advance(state);

    /* Create the StringNode dict */
    PyObject* node = PyDict_New();
    if (!node) return NULL;

    /* kind: "StringNode" */
    PyObject* kind = PyUnicode_FromString("StringNode");
    if (!kind) { Py_DECREF(node); return NULL; }
    if (PyDict_SetItemString(node, "kind", kind) < 0) {
        Py_DECREF(kind); Py_DECREF(node); return NULL;
    }
    Py_DECREF(kind);

    /* value: the decoded string (already decoded by lexer) */
    if (PyDict_SetItemString(node, "value", token->value) < 0) {
        Py_DECREF(node); return NULL;
    }

    /* location: length includes the parentheses */
    Py_ssize_t str_len = PyUnicode_GetLength(token->value);
    PyObject* location = make_location(token, str_len + 2);
    if (!location) { Py_DECREF(node); return NULL; }
    if (PyDict_SetItemString(node, "location", location) < 0) {
        Py_DECREF(location); Py_DECREF(node); return NULL;
    }
    Py_DECREF(location);

    return node;
}

/*
 * Parse an EXEC modifier >path or >{...} into an ExecNode dict.
 *
 * Valid targets:
 * - ValuePath (execute block at path)
 * - BlockNode (execute inline block)
 *
 * Invalid targets:
 * - ReferencePath (cannot execute a CellRef)
 */
static PyObject* parse_exec(ParserState* state) {
    TokenObject* exec_token = advance(state);  /* Consume EXEC */

    PyObject* target = NULL;

    /* Check for block target */
    if (check(state, TOKEN_LBRACE)) {
        target = parse_block(state);
        if (!target) return NULL;
    }
    /* Must be a path target */
    else if (check(state, TOKEN_PATH)) {
        target = parse_path(state);
        if (!target) return NULL;

        /* Cannot execute a ReferencePath */
        PyObject* kind = PyDict_GetItemString(target, "kind");
        if (kind && PyUnicode_CompareWithASCIIString(kind, "ReferencePath") == 0) {
            Py_DECREF(target);
            PyErr_Format(ParseError,
                         "Cannot execute a reference path (path with trailing '.') at line %zd, column %zd",
                         exec_token->line, exec_token->col);
            return NULL;
        }
    }
    else {
        /* No valid target */
        TokenObject* token = peek(state);
        PyErr_Format(ParseError,
                     "Expected path or block after '>' at line %zd, column %zd",
                     token->line, token->col);
        return NULL;
    }

    /* Create the ExecNode dict */
    PyObject* node = PyDict_New();
    if (!node) {
        Py_DECREF(target);
        return NULL;
    }

    /* kind: "ExecNode" */
    PyObject* kind = PyUnicode_FromString("ExecNode");
    if (!kind) {
        Py_DECREF(node);
        Py_DECREF(target);
        return NULL;
    }
    if (PyDict_SetItemString(node, "kind", kind) < 0) {
        Py_DECREF(kind);
        Py_DECREF(node);
        Py_DECREF(target);
        return NULL;
    }
    Py_DECREF(kind);

    /* target: the parsed path or block */
    if (PyDict_SetItemString(node, "target", target) < 0) {
        Py_DECREF(node);
        Py_DECREF(target);
        return NULL;
    }
    Py_DECREF(target);

    /* location */
    PyObject* location = make_location(exec_token, 1);
    if (!location) {
        Py_DECREF(node);
        return NULL;
    }
    if (PyDict_SetItemString(node, "location", location) < 0) {
        Py_DECREF(location);
        Py_DECREF(node);
        return NULL;
    }
    Py_DECREF(location);

    return node;
}

/*
 * Parse a STORE modifier !path or !path. into a StoreNode dict.
 *
 * Valid targets:
 * - ValuePath (store to cell value)
 * - ReferencePath (replace entire cell)
 */
static PyObject* parse_store(ParserState* state) {
    TokenObject* store_token = advance(state);  /* Consume STORE */

    /* Must be a path target */
    if (!check(state, TOKEN_PATH)) {
        TokenObject* token = peek(state);
        PyErr_Format(ParseError,
                     "Expected path after '!' at line %zd, column %zd",
                     token->line, token->col);
        return NULL;
    }

    PyObject* target = parse_path(state);
    if (!target) return NULL;

    /* Create the StoreNode dict */
    PyObject* node = PyDict_New();
    if (!node) {
        Py_DECREF(target);
        return NULL;
    }

    /* kind: "StoreNode" */
    PyObject* kind = PyUnicode_FromString("StoreNode");
    if (!kind) {
        Py_DECREF(node);
        Py_DECREF(target);
        return NULL;
    }
    if (PyDict_SetItemString(node, "kind", kind) < 0) {
        Py_DECREF(kind);
        Py_DECREF(node);
        Py_DECREF(target);
        return NULL;
    }
    Py_DECREF(kind);

    /* target: the parsed path */
    if (PyDict_SetItemString(node, "target", target) < 0) {
        Py_DECREF(node);
        Py_DECREF(target);
        return NULL;
    }
    Py_DECREF(target);

    /* location */
    PyObject* location = make_location(store_token, 1);
    if (!location) {
        Py_DECREF(node);
        return NULL;
    }
    if (PyDict_SetItemString(node, "location", location) < 0) {
        Py_DECREF(location);
        Py_DECREF(node);
        return NULL;
    }
    Py_DECREF(location);

    return node;
}

/*
 * Parse a single statement.
 */
static PyObject* parse_statement(ParserState* state) {
    if (check(state, TOKEN_INT)) {
        return parse_int(state);
    }
    else if (check(state, TOKEN_STRING)) {
        return parse_string(state);
    }
    else if (check(state, TOKEN_PATH)) {
        return parse_path(state);
    }
    else if (check(state, TOKEN_LBRACE)) {
        return parse_block(state);
    }
    else if (check(state, TOKEN_EXEC)) {
        return parse_exec(state);
    }
    else if (check(state, TOKEN_STORE)) {
        return parse_store(state);
    }
    else if (check(state, TOKEN_RBRACE)) {
        TokenObject* token = peek(state);
        PyErr_Format(ParseError,
                     "Unexpected '}' without matching '{' at line %zd, column %zd",
                     token->line, token->col);
        return NULL;
    }
    else {
        TokenObject* token = peek(state);
        PyErr_Format(ParseError, "Unexpected token at line %zd, column %zd",
                     token->line, token->col);
        return NULL;
    }
}

/* ==================== Main Parse Function ==================== */

PyObject* soma_c_parse(PyObject* self, PyObject* args) {
    (void)self;  /* Unused */

    const char* source;
    if (!PyArg_ParseTuple(args, "s", &source)) {
        return NULL;
    }

    /* Lex the source to get tokens */
    PyObject* lex_args = Py_BuildValue("(s)", source);
    if (!lex_args) return NULL;

    PyObject* tokens = soma_c_lex(NULL, lex_args);
    Py_DECREF(lex_args);
    if (!tokens) return NULL;

    /* Initialize parser state */
    ParserState state;
    state.tokens = tokens;
    state.current = 0;
    state.length = PyList_Size(tokens);

    /* Parse statements into a list */
    PyObject* body = PyList_New(0);
    if (!body) {
        Py_DECREF(tokens);
        return NULL;
    }

    while (!is_at_end(&state)) {
        PyObject* stmt = parse_statement(&state);
        if (!stmt) {
            Py_DECREF(body);
            Py_DECREF(tokens);
            return NULL;
        }
        if (PyList_Append(body, stmt) < 0) {
            Py_DECREF(stmt);
            Py_DECREF(body);
            Py_DECREF(tokens);
            return NULL;
        }
        Py_DECREF(stmt);
    }

    /* Create the Program dict */
    PyObject* program = PyDict_New();
    if (!program) {
        Py_DECREF(body);
        Py_DECREF(tokens);
        return NULL;
    }

    /* kind: "Program" */
    PyObject* kind = PyUnicode_FromString("Program");
    if (!kind) {
        Py_DECREF(program);
        Py_DECREF(body);
        Py_DECREF(tokens);
        return NULL;
    }
    if (PyDict_SetItemString(program, "kind", kind) < 0) {
        Py_DECREF(kind);
        Py_DECREF(program);
        Py_DECREF(body);
        Py_DECREF(tokens);
        return NULL;
    }
    Py_DECREF(kind);

    /* body: list of statement dicts */
    if (PyDict_SetItemString(program, "body", body) < 0) {
        Py_DECREF(program);
        Py_DECREF(body);
        Py_DECREF(tokens);
        return NULL;
    }
    Py_DECREF(body);

    /* location: default for Program */
    PyObject* loc = PyDict_New();
    if (!loc) {
        Py_DECREF(program);
        Py_DECREF(tokens);
        return NULL;
    }

    PyObject* one = PyLong_FromLong(1);
    PyObject* zero = PyLong_FromLong(0);
    if (!one || !zero) {
        Py_XDECREF(one);
        Py_XDECREF(zero);
        Py_DECREF(loc);
        Py_DECREF(program);
        Py_DECREF(tokens);
        return NULL;
    }

    if (PyDict_SetItemString(loc, "line", one) < 0 ||
        PyDict_SetItemString(loc, "column", one) < 0 ||
        PyDict_SetItemString(loc, "length", zero) < 0) {
        Py_DECREF(one);
        Py_DECREF(zero);
        Py_DECREF(loc);
        Py_DECREF(program);
        Py_DECREF(tokens);
        return NULL;
    }
    Py_DECREF(one);
    Py_DECREF(zero);

    if (PyDict_SetItemString(program, "location", loc) < 0) {
        Py_DECREF(loc);
        Py_DECREF(program);
        Py_DECREF(tokens);
        return NULL;
    }
    Py_DECREF(loc);

    Py_DECREF(tokens);
    return program;
}
