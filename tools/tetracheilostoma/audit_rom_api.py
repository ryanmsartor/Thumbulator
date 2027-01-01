#!/usr/bin/env python3
# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later
"""Audit Thumby ROM API use and Tetracheilostoma registrations."""

import argparse
import ast
import collections
import re
import warnings
from pathlib import Path


MODULE_RE = re.compile(r'mp_obj_new_module\s*\(\s*qstr_from_str\(\s*"([^"]+)"')
ATTRIBUTE_RE = re.compile(
    r'tetracheilostoma_add_attribute\s*\(\s*[^,]+,\s*"([^"]+)"'
)
DICT_SET_RE = re.compile(r'dict_set\s*\(\s*[^,]+,\s*"([^"]+)"')


def parse_python(path):
    try:
        with warnings.catch_warnings():
            warnings.simplefilter('ignore', SyntaxWarning)
            return ast.parse(path.read_text(errors='replace'), filename=str(path))
    except (OSError, SyntaxError, ValueError) as error:
        return error


def dotted_name(node):
    if isinstance(node, ast.Name):
        return node.id
    if isinstance(node, ast.Attribute):
        parent = dotted_name(node.value)
        return f'{parent}.{node.attr}' if parent else node.attr
    return ''


def python_summary(paths, root):
    imports = collections.Counter()
    calls = collections.Counter()
    definitions = collections.Counter()
    thumby_attributes = collections.Counter()
    machine_attributes = collections.Counter()
    files = []
    for path in sorted(paths):
        tree = parse_python(path)
        if isinstance(tree, Exception):
            continue
        files.append(path.relative_to(root))
        thumby_names = {'thumby'}
        machine_names = {'machine'}
        for node in ast.walk(tree):
            if isinstance(node, ast.Import):
                for alias in node.names:
                    imports[alias.name] += 1
                    if alias.name == 'thumby':
                        thumby_names.add(alias.asname or alias.name)
                    if alias.name == 'machine':
                        machine_names.add(alias.asname or alias.name)
            elif isinstance(node, ast.ImportFrom):
                imports[node.module or ''] += 1
                for alias in node.names:
                    if alias.name != '*':
                        definitions[f'{node.module or ""}.{alias.name}'] += 1
            elif isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
                if node.col_offset == 0:
                    definitions[node.name] += 1
            elif isinstance(node, ast.Call):
                name = dotted_name(node.func)
                if name:
                    calls[name] += 1
            elif isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name):
                if node.value.id in thumby_names:
                    thumby_attributes[node.attr] += 1
                elif node.value.id in machine_names:
                    machine_attributes[node.attr] += 1
    return {
        'files': files,
        'imports': imports,
        'calls': calls,
        'definitions': definitions,
        'thumby_attributes': thumby_attributes,
        'machine_attributes': machine_attributes,
    }


def registered_symbols(source_paths, root):
    modules = collections.Counter()
    attributes = collections.Counter()
    for path in sorted(source_paths):
        try:
            text = path.read_text(errors='replace')
        except OSError:
            continue
        relative = path.relative_to(root)
        for name in MODULE_RE.findall(text):
            modules[name] += 1
        for name in ATTRIBUTE_RE.findall(text) + DICT_SET_RE.findall(text):
            attributes[name] += 1
    return modules, attributes


def print_counter(title, values, limit):
    print(f'\n## {title}\n')
    if not values:
        print('(none)')
        return
    for name, count in values.most_common(limit):
        print(f'- `{name}`: {count}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path, help='CoreThumbyFiles directory')
    parser.add_argument('corpus', type=Path, help='TinyCircuits-Thumby-Games directory')
    parser.add_argument('runtime', type=Path, help='Tetracheilostoma runtime source directory')
    parser.add_argument('--limit', type=int, default=100, help='maximum entries per section')
    args = parser.parse_args()
    if args.limit <= 0:
        parser.error('--limit must be positive')
    for path in (args.rom, args.corpus, args.runtime):
        if not path.is_dir():
            parser.error(f'not a directory: {path}')

    rom = python_summary(args.rom.rglob('*.py'), args.rom)
    corpus = python_summary(args.corpus.rglob('*.py'), args.corpus)
    modules, attributes = registered_symbols(
        list(args.runtime.rglob('*.c')) + list(args.runtime.rglob('*.h')),
        args.runtime,
    )
    print(f'# ROM API audit: {len(rom["files"])} ROM files, {len(corpus["files"])} corpus files')
    print_counter('ROM imports', rom['imports'], args.limit)
    print_counter('ROM call targets', rom['calls'], args.limit)
    print_counter('ROM top-level definitions', rom['definitions'], args.limit)
    print_counter('Registered native modules', modules, args.limit)
    print_counter('Registered native attributes', attributes, args.limit)
    print_counter('Corpus thumby attributes', corpus['thumby_attributes'], args.limit)
    print_counter('Corpus machine attributes', corpus['machine_attributes'], args.limit)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
