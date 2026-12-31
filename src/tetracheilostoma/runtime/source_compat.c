// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "source_compat.h"
#include "viper_shift_source.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static bool ident_start(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool ident_char(char c)
{
    return ident_start(c) || (c >= '0' && c <= '9');
}

static void skip_space(const char *s, size_t *p, size_t end)
{
    while (*p < end && (s[*p] == ' ' || s[*p] == '\t')) ++*p;
}

/* Handle plain, single-line signatures with simple annotations. Unrecognized
 * signatures retain the existing bytecode fallback instead of guessing at
 * Python syntax. Insert into the first statement to preserve line numbers. */
static int pointer_prologue(const char *s, size_t length, size_t decorator_end,
                            char **prologue, size_t *prologue_len, size_t *insertion)
{
    size_t line = decorator_end + 1, end, p, indent, used = 0;
    char *out;
    if (line >= length) return false;
    end = line;
    while (end < length && s[end] != '\n') ++end;
    p = line;
    skip_space(s, &p, end);
    indent = p - line;
    if (end - p < 4 || memcmp(s + p, "def ", 4) != 0) return false;
    p += 4;
    skip_space(s, &p, end);
    if (p == end || !ident_start(s[p])) return false;
    while (p < end && ident_char(s[p])) ++p;
    skip_space(s, &p, end);
    if (p == end || s[p++] != '(') return false;
    /* Each emitted assignment is shorter than three times its parameter. */
    if (end - line > (SIZE_MAX - 1) / 4) return false;
    out = malloc((end - line) * 4 + 1);
    if (out == NULL) return -1;
    for (;;) {
        size_t name, name_len, type, type_len;
        skip_space(s, &p, end);
        if (p < end && s[p] == ')') { ++p; break; }
        if (p == end || !ident_start(s[p])) goto unsupported;
        name = p++;
        while (p < end && ident_char(s[p])) ++p;
        name_len = p - name;
        skip_space(s, &p, end);
        if (p < end && s[p] == ':') {
            ++p;
            skip_space(s, &p, end);
            type = p;
            if (p == end || !ident_start(s[p])) goto unsupported;
            while (p < end && ident_char(s[p])) ++p;
            type_len = p - type;
            if ((type_len == 4 && memcmp(s + type, "ptr8", 4) == 0) ||
                (type_len == 5 && (memcmp(s + type, "ptr16", 5) == 0 || memcmp(s + type, "ptr32", 5) == 0))) {
                memcpy(out + used, s + name, name_len); used += name_len;
                out[used++] = '=';
                memcpy(out + used, s + type, type_len); used += type_len;
                out[used++] = '(';
                memcpy(out + used, s + name, name_len); used += name_len;
                out[used++] = ')'; out[used++] = ';'; out[used++] = ' ';
            }
        }
        skip_space(s, &p, end);
        if (p < end && s[p] == ',') { ++p; continue; }
        if (p < end && s[p] == ')') { ++p; break; }
        goto unsupported;
    }
    skip_space(s, &p, end);
    if (p == end || s[p++] != ':') goto unsupported;
    skip_space(s, &p, end);
    if (p < end && s[p] != '#' && s[p] != '\r') goto unsupported;
    if (used == 0) goto unsupported;
    line = end + (end < length);
    while (line < length) {
        end = line;
        while (end < length && s[end] != '\n') ++end;
        p = line;
        skip_space(s, &p, end);
        if (p < end && s[p] != '\r' && s[p] != '#') {
            if (p - line <= indent || s[p] == '\'' || s[p] == '"' || s[p] == '@') goto unsupported;
            /* Compound statements cannot follow a semicolon. */
            static const char *const compounds[] = {
                "if", "for", "while", "try", "with", "def", "class", "async", "match"
            };
            for (size_t i = 0; i < sizeof(compounds) / sizeof(compounds[0]); ++i) {
                size_t n = strlen(compounds[i]);
                if (end - p >= n && memcmp(s + p, compounds[i], n) == 0 &&
                    (p + n == end || !ident_char(s[p + n]))) goto unsupported;
            }
            *prologue = out;
            *prologue_len = used;
            *insertion = p;
            return true;
        }
        line = end + (end < length);
    }
unsupported:
    free(out);
    return false;
}

static bool decorator_line(const char *source, size_t begin, size_t end, const char *decorator)
{
    size_t pos = begin;
    size_t decorator_length = strlen(decorator);
    while (pos < end && (source[pos] == ' ' || source[pos] == '\t')) ++pos;
    if (end - pos < decorator_length || memcmp(source + pos, decorator, decorator_length) != 0)
        return false;
    pos += decorator_length;
    if (pos < end && source[pos] != ' ' && source[pos] != '\t' && source[pos] != '\r' && source[pos] != '#')
        return false;
    while (pos < end && (source[pos] == ' ' || source[pos] == '\t' || source[pos] == '\r')) ++pos;
    return pos == end || source[pos] == '#';
}

char *tetracheilostoma_source_strip_emit_decorators(const char *source, size_t length,
                                                   size_t *output_length)
{
    char *copy = malloc(length == 0 ? 1 : length);
    char quote = 0;
    bool triple = false;
    size_t line_begin = 0;
    if (copy == NULL) return NULL;
    if (length != 0) memcpy(copy, source, length);
    while (line_begin < length) {
        size_t line_end = line_begin;
        size_t pos;
        while (line_end < length && source[line_end] != '\n') ++line_end;
        if (quote == 0 && (decorator_line(source, line_begin, line_end, "@micropython.native") ||
                           decorator_line(source, line_begin, line_end, "@micropython.viper"))) {
            size_t blank_end = line_end;
            if (blank_end > line_begin && source[blank_end - 1] == '\r') --blank_end;
            memset(copy + line_begin, ' ', blank_end - line_begin);
        }
        pos = line_begin;
        while (pos < line_end) {
            char current = source[pos];
            if (quote != 0) {
                if (current == '\\') {
                    pos += pos + 1 < length ? 2 : 1;
                    continue;
                }
                if (current == quote) {
                    if (triple && pos + 2 < length && source[pos + 1] == quote && source[pos + 2] == quote) {
                        quote = 0;
                        triple = false;
                        pos += 3;
                        continue;
                    }
                    if (!triple) quote = 0;
                }
                ++pos;
                continue;
            }
            if (current == '#') break;
            if (current == '\'' || current == '"') {
                quote = current;
                triple = pos + 2 < length && source[pos + 1] == current && source[pos + 2] == current;
                pos += triple ? 3 : 1;
                continue;
            }
            ++pos;
        }
        if (quote != 0 && !triple && line_end < length && source[line_end] == '\n') quote = 0;
        line_begin = line_end + (line_end < length ? 1 : 0);
    }
    size_t extra = 0;
    line_begin = 0;
    while (line_begin < length) {
        size_t line_end = line_begin, pos = line_begin, insertion, prologue_len;
        char *prologue, *resized;
        while (line_end < length && source[line_end] != '\n') ++line_end;
        skip_space(source, &pos, line_end);
        int found = 0;
        if (pos < line_end && source[pos] == '@' && copy[pos + extra] == ' ' &&
            decorator_line(source, line_begin, line_end, "@micropython.viper"))
            found = pointer_prologue(source, length, line_end, &prologue, &prologue_len, &insertion);
        if (found < 0) { free(copy); return NULL; }
        if (found) {
            if (prologue_len > SIZE_MAX - length - extra) { free(prologue); free(copy); return NULL; }
            resized = realloc(copy, length + extra + prologue_len);
            if (resized == NULL) { free(prologue); free(copy); return NULL; }
            copy = resized;
            memmove(copy + insertion + extra + prologue_len, copy + insertion + extra,
                    length - insertion);
            memcpy(copy + insertion + extra, prologue, prologue_len);
            free(prologue);
            extra += prologue_len;
        }
        line_begin = line_end + (line_end < length);
    }
    char *translated = tetracheilostoma_viper_shift_source(source, length, copy, length + extra, output_length);
    free(copy);
    return translated;
}
