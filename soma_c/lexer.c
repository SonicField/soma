#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "lexer.h"
#include "token.h"
#include "token_kind.h"
#include "error.h"

/* Helper: check if character is whitespace */
static int is_whitespace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* Helper: check if character is a delimiter (whitespace or brace or string start) */
static int is_delimiter(char c) {
    return is_whitespace(c) || c == '{' || c == '}' || c == '(' || c == '\0';
}

/* Helper: check if character is a hex digit */
static int is_hex_digit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* Helper: convert hex character to integer value */
static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 0;  /* Should never be reached if is_hex_digit was checked */
}

/*
 * Encode a Unicode codepoint to UTF-8.
 * Returns the number of bytes written (1-4), or 0 on error.
 * buf must have at least 4 bytes of space.
 */
static int encode_utf8(unsigned long codepoint, char* buf) {
    if (codepoint <= 0x7F) {
        buf[0] = (char)codepoint;
        return 1;
    } else if (codepoint <= 0x7FF) {
        buf[0] = (char)(0xC0 | (codepoint >> 6));
        buf[1] = (char)(0x80 | (codepoint & 0x3F));
        return 2;
    } else if (codepoint <= 0xFFFF) {
        buf[0] = (char)(0xE0 | (codepoint >> 12));
        buf[1] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (codepoint & 0x3F));
        return 3;
    } else if (codepoint <= 0x10FFFF) {
        buf[0] = (char)(0xF0 | (codepoint >> 18));
        buf[1] = (char)(0x80 | ((codepoint >> 12) & 0x3F));
        buf[2] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        buf[3] = (char)(0x80 | (codepoint & 0x3F));
        return 4;
    }
    return 0;  /* Invalid codepoint */
}

/*
 * Lex a string literal starting at position p where *p == '('.
 *
 * Parameters:
 *   p      - pointer to '(' in source
 *   line   - pointer to current line number (updated on newlines)
 *   col    - pointer to current column number (updated)
 *   result - list to append the STRING token to
 *
 * Returns:
 *   Pointer to character after closing ')' on success, NULL on error.
 *   On error, a Python exception is set.
 */
static const char* lex_string(const char* p, Py_ssize_t* line, Py_ssize_t* col,
                              PyObject* result) {
    Py_ssize_t start_line = *line;
    Py_ssize_t start_col = *col;

    /* Skip opening '(' */
    p++;
    (*col)++;

    /* Dynamic buffer for decoded string content */
    size_t buf_cap = 64;
    size_t buf_len = 0;
    char* buf = PyMem_Malloc(buf_cap);
    if (!buf) {
        PyErr_NoMemory();
        return NULL;
    }

    #define APPEND_CHAR(c) do { \
        if (buf_len >= buf_cap) { \
            buf_cap *= 2; \
            char* new_buf = PyMem_Realloc(buf, buf_cap); \
            if (!new_buf) { \
                PyMem_Free(buf); \
                PyErr_NoMemory(); \
                return NULL; \
            } \
            buf = new_buf; \
        } \
        buf[buf_len++] = (c); \
    } while(0)

    while (*p != '\0') {
        char ch = *p;

        if (ch == ')') {
            /* End of string - create token and return */
            p++;
            (*col)++;

            PyObject* value = PyUnicode_DecodeUTF8(buf, (Py_ssize_t)buf_len, NULL);
            PyMem_Free(buf);
            if (!value) return NULL;

            TokenObject* token = Token_New(TOKEN_STRING, value, start_line, start_col);
            Py_DECREF(value);
            if (!token) return NULL;

            if (PyList_Append(result, (PyObject*)token) < 0) {
                Py_DECREF(token);
                return NULL;
            }
            Py_DECREF(token);
            return p;
        }

        if (ch == '\\') {
            /* Start of \HEX\ escape sequence */
            Py_ssize_t esc_start_line = *line;
            Py_ssize_t esc_start_col = *col;

            p++;
            (*col)++;

            if (*p == '\0') {
                PyMem_Free(buf);
                PyErr_Format(LexError, "Unterminated unicode escape in string at line %zd, column %zd",
                            esc_start_line, esc_start_col);
                return NULL;
            }

            /* Check for empty escape (immediately followed by another backslash) */
            if (*p == '\\') {
                PyMem_Free(buf);
                PyErr_Format(LexError, "Empty unicode escape in string at line %zd, column %zd",
                            esc_start_line, esc_start_col);
                return NULL;
            }

            /* Scan hex digits until closing backslash */
            unsigned long codepoint = 0;
            int found_closing = 0;

            while (*p != '\0') {
                char hex_ch = *p;

                if (hex_ch == '\\') {
                    /* Found closing backslash */
                    found_closing = 1;
                    p++;
                    (*col)++;
                    break;
                }

                if (!is_hex_digit(hex_ch)) {
                    PyMem_Free(buf);
                    PyErr_Format(LexError, "Non-hex digit in unicode escape in string at line %zd, column %zd",
                                esc_start_line, esc_start_col);
                    return NULL;
                }

                /* Accumulate codepoint (guard against overflow) */
                codepoint = codepoint * 16 + hex_value(hex_ch);
                if (codepoint > 0x10FFFF) {
                    /* Still valid hex but will be invalid codepoint - continue scanning */
                }

                if (hex_ch == '\n') {
                    (*line)++;
                    *col = 1;
                } else {
                    (*col)++;
                }
                p++;
            }

            if (!found_closing) {
                PyMem_Free(buf);
                PyErr_Format(LexError, "Unterminated unicode escape in string at line %zd, column %zd",
                            esc_start_line, esc_start_col);
                return NULL;
            }

            /* Check valid codepoint range */
            if (codepoint > 0x10FFFF) {
                PyMem_Free(buf);
                PyErr_Format(LexError, "Invalid unicode codepoint in string at line %zd, column %zd",
                            esc_start_line, esc_start_col);
                return NULL;
            }

            /* Encode codepoint to UTF-8 and append to buffer */
            char utf8_buf[4];
            int utf8_len = encode_utf8(codepoint, utf8_buf);
            for (int i = 0; i < utf8_len; i++) {
                APPEND_CHAR(utf8_buf[i]);
            }
            continue;
        }

        /* Ordinary character inside string */
        APPEND_CHAR(ch);
        if (ch == '\n') {
            (*line)++;
            *col = 1;
        } else {
            (*col)++;
        }
        p++;
    }

    /* EOF without closing ')' */
    PyMem_Free(buf);
    PyErr_Format(LexError, "Unterminated string literal at line %zd, column %zd",
                start_line, start_col);
    return NULL;

    #undef APPEND_CHAR
}

PyObject* soma_c_lex(PyObject* self, PyObject* args) {
    (void)self;  /* Unused */

    const char* source;
    if (!PyArg_ParseTuple(args, "s", &source)) {
        return NULL;
    }

    PyObject* result = PyList_New(0);
    if (!result) return NULL;

    Py_ssize_t line = 1;
    Py_ssize_t col = 1;
    const char* p = source;

    while (*p != '\0') {
        /* Skip whitespace, tracking position */
        if (is_whitespace(*p)) {
            if (*p == '\n') {
                line++;
                col = 1;
            } else {
                col++;
            }
            p++;
            continue;
        }

        /* STRING: parenthesised string literals */
        if (*p == '(') {
            const char* new_p = lex_string(p, &line, &col, result);
            if (!new_p) goto error;
            p = new_p;
            continue;
        }

        /* LBRACE */
        if (*p == '{') {
            PyObject* value = PyUnicode_FromString("{");
            if (!value) goto error;
            TokenObject* token = Token_New(TOKEN_LBRACE, value, line, col);
            Py_DECREF(value);
            if (!token) goto error;
            if (PyList_Append(result, (PyObject*)token) < 0) {
                Py_DECREF(token);
                goto error;
            }
            Py_DECREF(token);
            p++;
            col++;
            continue;
        }

        /* RBRACE */
        if (*p == '}') {
            PyObject* value = PyUnicode_FromString("}");
            if (!value) goto error;
            TokenObject* token = Token_New(TOKEN_RBRACE, value, line, col);
            Py_DECREF(value);
            if (!token) goto error;
            if (PyList_Append(result, (PyObject*)token) < 0) {
                Py_DECREF(token);
                goto error;
            }
            Py_DECREF(token);
            p++;
            col++;
            continue;
        }

        /* EXEC (>) or STORE (!) modifier handling */
        if (*p == '>' || *p == '!') {
            char modifier = *p;
            Py_ssize_t start_col = col;
            char next_ch = *(p + 1);

            /* Check if standalone: next is EOF, whitespace, or '}' */
            if (next_ch == '\0' || is_whitespace(next_ch) || next_ch == '}') {
                /* Standalone form: treat as PATH */
                PyObject* value = PyUnicode_FromStringAndSize(p, 1);
                if (!value) goto error;
                TokenObject* token = Token_New(TOKEN_PATH, value, line, start_col);
                Py_DECREF(value);
                if (!token) goto error;
                if (PyList_Append(result, (PyObject*)token) < 0) {
                    Py_DECREF(token);
                    goto error;
                }
                Py_DECREF(token);
                p++;
                col++;
                continue;
            }

            /* Attached modifier form: validate the target */
            char second_ch = *(p + 2);  /* May be '\0' */

            /* Forbid attaching modifiers to strings */
            if (next_ch == '(') {
                RAISE_LEX_ERROR("Modifier cannot target a string literal", line, start_col);
            }

            /* Special-case: '!{...}' is illegal: cannot store directly to a block */
            if (modifier == '!' && next_ch == '{') {
                RAISE_LEX_ERROR("Modifier '!' cannot target a block", line, start_col);
            }

            /* Forbid numeric-like targets:
               If target starts with digit, or with +/- followed by digit */
            int next_is_digit = (next_ch >= '0' && next_ch <= '9');
            int next_is_signed_digit = ((next_ch == '+' || next_ch == '-') &&
                                        second_ch >= '0' && second_ch <= '9');
            if (next_is_digit || next_is_signed_digit) {
                RAISE_LEX_ERROR("Modifier cannot target numeric-like token", line, start_col);
            }

            /* Forbid modifier-prefixed targets, except for single-character case */
            if (next_ch == '!' || next_ch == '>') {
                /* Allowed only if i+2 is EOF, whitespace, or brace */
                if (second_ch != '\0' && !is_whitespace(second_ch) &&
                    second_ch != '{' && second_ch != '}') {
                    RAISE_LEX_ERROR("Modifier cannot target another modifier with continuation", line, start_col);
                }
            }

            /* Emit EXEC or STORE token */
            TokenKindValue kind = (modifier == '>') ? TOKEN_EXEC : TOKEN_STORE;
            PyObject* value = PyUnicode_FromStringAndSize(p, 1);
            if (!value) goto error;
            TokenObject* token = Token_New(kind, value, line, start_col);
            Py_DECREF(value);
            if (!token) goto error;
            if (PyList_Append(result, (PyObject*)token) < 0) {
                Py_DECREF(token);
                goto error;
            }
            Py_DECREF(token);
            p++;
            col++;
            continue;
        }

        /* COMMENT: ')' at token start begins a line comment */
        if (*p == ')') {
            /* Skip the ')' */
            p++;
            col++;

            /* Skip until line terminator or EOF */
            while (*p != '\0' && *p != '\n' && *p != '\r') {
                p++;
                col++;
            }

            /* Handle line ending */
            if (*p == '\r') {
                p++;
                /* Optional '\n' in CRLF */
                if (*p == '\n') {
                    p++;
                }
                line++;
                col = 1;
            } else if (*p == '\n') {
                p++;
                line++;
                col = 1;
            }
            /* EOF case: just continue, loop will exit */

            continue;
        }

        /* INT: signed or unsigned integer */
        /* Candidate if: starts with digit, or starts with +/- and next char is digit */
        int is_digit = (*p >= '0' && *p <= '9');
        int is_signed_int = ((*p == '+' || *p == '-') &&
                            *(p+1) >= '0' && *(p+1) <= '9');

        if (is_digit || is_signed_int) {
            const char* start = p;
            Py_ssize_t start_col = col;

            /* Consume optional sign */
            if (*p == '+' || *p == '-') {
                p++;
                col++;
            }

            /* Consume all digits */
            while (*p >= '0' && *p <= '9') {
                p++;
                col++;
            }

            /* What follows must be delimiter (EOF, whitespace, or brace) */
            if (!is_delimiter(*p)) {
                /* Illegal numeric literal */
                RAISE_LEX_ERROR("Illegal numeric literal", line, start_col);
            }

            /* Valid INT token */
            Py_ssize_t len = p - start;
            PyObject* value = PyUnicode_FromStringAndSize(start, len);
            if (!value) goto error;
            TokenObject* token = Token_New(TOKEN_INT, value, line, start_col);
            Py_DECREF(value);
            if (!token) goto error;
            if (PyList_Append(result, (PyObject*)token) < 0) {
                Py_DECREF(token);
                goto error;
            }
            Py_DECREF(token);
            continue;
        }

        /* PATH: any sequence until whitespace or braces */
        {
            const char* start = p;
            Py_ssize_t start_col = col;
            while (!is_delimiter(*p)) {
                p++;
                col++;
            }
            Py_ssize_t len = p - start;
            PyObject* value = PyUnicode_FromStringAndSize(start, len);
            if (!value) goto error;
            TokenObject* token = Token_New(TOKEN_PATH, value, line, start_col);
            Py_DECREF(value);
            if (!token) goto error;
            if (PyList_Append(result, (PyObject*)token) < 0) {
                Py_DECREF(token);
                goto error;
            }
            Py_DECREF(token);
        }
    }

    /* Append EOF token */
    {
        PyObject* value = PyUnicode_FromString("");
        if (!value) goto error;
        TokenObject* token = Token_New(TOKEN_EOF, value, line, col);
        Py_DECREF(value);
        if (!token) goto error;
        if (PyList_Append(result, (PyObject*)token) < 0) {
            Py_DECREF(token);
            goto error;
        }
        Py_DECREF(token);
    }

    return result;

error:
    Py_DECREF(result);
    return NULL;
}
