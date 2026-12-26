// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "source_compat.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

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

char *tetracheilostoma_source_strip_emit_decorators(const char *source, size_t length)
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
    return copy;
}
