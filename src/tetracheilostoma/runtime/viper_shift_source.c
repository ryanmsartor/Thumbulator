// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "viper_shift_source.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *name; size_t length; } parameter;

static bool start(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static bool ident(char c) { return start(c) || (c >= '0' && c <= '9'); }
static void spaces(const char **p, const char *end) { while (*p < end && **p == ' ') ++*p; }
static const char *line_end(const char *p, const char *end)
{ const char *q = memchr(p, '\n', (size_t)(end - p)); return q ? q : end; }
static const char *next_line(const char *p, const char *end)
{ p = line_end(p, end); return p < end ? p + 1 : end; }
static bool word(const char **p, const char *end, const char *s)
{
    size_t n = strlen(s);
    if ((size_t)(end - *p) < n || memcmp(*p, s, n) || (*p + n < end && ident((*p)[n]))) return false;
    *p += n;
    return true;
}

/* Accept only a simple, single-line signature. Other Viper functions retain
 * their previous fallback. Parameters are slices of the original source. */
static bool signature(const char *p, const char *end, parameter *params, size_t *count, size_t *indent)
{
    const char *begin = p;
    spaces(&p, end); *indent = (size_t)(p - begin);
    if (!word(&p, end, "def") || p == end || *p++ != ' ') return false;
    spaces(&p, end);
    if (p == end || !start(*p)) return false;
    while (p < end && ident(*p)) ++p;
    spaces(&p, end);
    if (p == end || *p++ != '(') return false;
    *count = 0;
    for (;;) {
        spaces(&p, end);
        if (p < end && *p == ')') { ++p; break; }
        if (p == end || !start(*p)) return false;
        const char *name = p++;
        while (p < end && ident(*p)) ++p;
        size_t n = (size_t)(p - name);
        spaces(&p, end);
        if (p < end && *p == ':') {
            ++p; spaces(&p, end);
            if (word(&p, end, "int") || word(&p, end, "uint")) {
                if (*count == 32) return false;
                params[(*count)++] = (parameter){name, n};
            } else return false;
        }
        spaces(&p, end);
        if (p < end && *p == ',') { ++p; continue; }
        if (p < end && *p == ')') { ++p; break; }
        return false;
    }
    spaces(&p, end);
    if (end - p >= 2 && p[0] == '-' && p[1] == '>') {
        p += 2; spaces(&p, end);
        if (p == end || !start(*p)) return false;
        while (p < end && ident(*p)) ++p;
        spaces(&p, end);
    }
    return p < end && *p++ == ':' && (spaces(&p, end), p == end || *p == '\r' || *p == '#');
}

/* Keep out strings, explicit line continuations and nested scopes. This is a
 * deliberately conservative lexical subset, not a general Python parser. */
static bool safe_body(const char *p, const char *end, size_t indent)
{
    while (p < end) {
        const char *e = line_end(p, end), *q = p;
        spaces(&q, e);
        if (q < e && *q != '#' && *q != '\r' && (size_t)(q - p) <= indent) break;
        if (memchr(p, '\'', (size_t)(e-p)) || memchr(p, '"', (size_t)(e-p)) ||
            memchr(p, '\\', (size_t)(e-p)) || memchr(p, '\t', (size_t)(e-p))) return false;
        if (q < e && (*q == '@' || (e-q >= 4 && !memcmp(q, "def ", 4)) ||
                     (e-q >= 6 && !memcmp(q, "class ", 6)) ||
                     (e-q >= 6 && !memcmp(q, "async ", 6)))) return false;
        /* Comprehensions and lambdas introduce independent name scopes. */
        for (const char *s = p; s < e; ++s) {
            if ((e-s >= 5 && !memcmp(s, " for ", 5)) ||
                (e-s >= 6 && !memcmp(s, "lambda", 6) && (s == p || !ident(s[-1])) &&
                 (s+6 == e || !ident(s[6])))) return false;
        }
        p = next_line(p, end);
    }
    return true;
}

/* Recognize a parenthesized decimal literal << annotated parameter, with an
 * optional decimal offset on the count. No expression parsing is inferred. */
static const char *shift(const char *p, const char *end, parameter *params, size_t count,
                         const char **lhs, size_t *lhs_n, const char **rhs, size_t *rhs_n)
{
    if (*p++ != '(') return NULL;
    spaces(&p, end); *lhs = p;
    uint32_t value = 0; size_t digits = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        if (++digits > 10 || value > (UINT32_C(2147483647) - (unsigned)(*p-'0')) / 10) return NULL;
        value = value * 10 + (unsigned)(*p++-'0');
    }
    if (!digits || (digits > 1 && **lhs == '0')) return NULL;
    *lhs_n = digits; spaces(&p, end);
    if (end-p < 2 || p[0] != '<' || p[1] != '<') return NULL;
    p += 2; spaces(&p, end); *rhs = p;
    if (p == end || !start(*p)) return NULL;
    while (p < end && ident(*p)) ++p;
    size_t n = (size_t)(p - *rhs); bool found = false;
    for (size_t i = 0; i < count; ++i)
        if (params[i].length == n && !memcmp(params[i].name, *rhs, n)) found = true;
    if (!found) return NULL;
    spaces(&p, end);
    if (p < end && (*p == '-' || *p == '+')) {
        ++p; spaces(&p, end);
        const char *d = p;
        while (p < end && *p >= '0' && *p <= '9') ++p;
        if (p == d || p-d > 9 || (p-d > 1 && *d == '0')) return NULL;
        spaces(&p, end);
    }
    *rhs_n = (size_t)(p - *rhs);
    return p < end && *p == ')' ? p + 1 : NULL;
}

char *tetracheilostoma_viper_shift_source(const char *original, size_t original_length,
                                          const char *normalized, size_t normalized_length,
                                          size_t *result_length)
{
    if (normalized_length > (SIZE_MAX - 1) / 8) return NULL;
    char *out = malloc(normalized_length * 8 + 1), *w = out;
    if (!out) return NULL;
    const char *o = original, *oe = original + original_length;
    const char *p = normalized, *end = normalized + normalized_length;
    parameter params[32]; size_t count = 0, indent = 0;
    bool pending = false, active = false;
    while (p < end && o < oe) {
        const char *e = line_end(p, end), *orig_end = line_end(o, oe), *q = p;
        spaces(&q, e);
        if (active && q < e && *q != '#' && *q != '\r' && (size_t)(q-p) <= indent) active = false;
        if (pending) {
            active = signature(o, orig_end, params, &count, &indent) &&
                     safe_body(next_line(p, end), end, indent);
            pending = false;
        } else {
            const char *d = o; spaces(&d, orig_end);
            static const char marker[] = "@micropython.viper";
            size_t n = sizeof(marker)-1;
            if ((size_t)(orig_end-d) >= n && !memcmp(d, marker, n) &&
                (d+n == orig_end || d[n] == ' ' || d[n] == '\r' || d[n] == '#') &&
                q == e) pending = true;
        }
        const char *comment = memchr(p, '#', (size_t)(e-p));
        while (p < e) {
            const char *lhs, *rhs, *after; size_t lhs_n, rhs_n;
            if (active && (!comment || p < comment) && *p == '(' &&
                (after = shift(p, comment ? comment : e, params, count, &lhs, &lhs_n, &rhs, &rhs_n))) {
                static const char prefix[] = "_tetra_viper_lshift(";
                memcpy(w, prefix, sizeof(prefix)-1); w += sizeof(prefix)-1;
                memcpy(w, lhs, lhs_n); w += lhs_n; *w++ = ',';
                memcpy(w, rhs, rhs_n); w += rhs_n;
                memcpy(w, ",False)", 7); w += 7; p = after;
            } else *w++ = *p++;
        }
        if (p < end) *w++ = *p++;
        o = next_line(o, oe);
    }
    while (p < end) *w++ = *p++;
    *result_length = (size_t)(w-out);
    return out;
}
