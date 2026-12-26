# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

"""Compare one local scalar Viper function with its bytecode form."""

import argparse
import ast
import pathlib
import re
import subprocess
import sys


FUNCTION = "smoothstep_f10"
INT32_MIN = -(1 << 31)
INT32_MAX = (1 << 31) - 1
CASES = (INT32_MIN,) + tuple(range(-1, 1026)) + (INT32_MAX,)


def check_int32_intermediates(value):
    """Check the candidate's clamped fixed-point intermediates fit int32."""
    x = min(1024, max(0, value))
    x2 = x * x
    x3_numerator = x2 * x + 0x200
    x3 = x3_numerator >> 10
    result_numerator = 3 * x2 - 2 * x3 + 0x200
    for intermediate in (x, x2, x3_numerator, x3, result_numerator):
        if not INT32_MIN <= intermediate <= INT32_MAX:
            raise AssertionError(f"int32 overflow risk for input {value}: {intermediate}")


def extract_viper_function(path):
    source = pathlib.Path(path).read_text(encoding="utf-8")
    tree = ast.parse(source, filename=str(path))
    matches = [
        node
        for node in ast.walk(tree)
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef))
        and node.name == FUNCTION
        and any(
            isinstance(decorator, ast.Attribute) and decorator.attr == "viper"
            for decorator in node.decorator_list
        )
    ]
    if len(matches) != 1:
        raise ValueError(f"expected one @micropython.viper {FUNCTION} in {path}")

    function = matches[0]
    if len(function.decorator_list) != 1 or function.end_lineno is None:
        raise ValueError(f"unexpected decorators or source shape for {FUNCTION}")
    start = function.decorator_list[0].lineno - 1
    lines = source.splitlines()
    original = "\n".join(lines[start:function.end_lineno]) + "\n"
    if not original.startswith("@micropython.viper"):
        raise ValueError(f"expected a standalone Viper decorator for {FUNCTION}")

    bytecode = original.replace("@micropython.viper", "", 1)
    bytecode, replacements = re.subn(
        rf"(\bdef\s+){re.escape(FUNCTION)}\b",
        rf"\1bytecode_{FUNCTION}",
        bytecode,
        count=1,
    )
    if replacements != 1:
        raise ValueError(f"could not rename bytecode reference for {FUNCTION}")
    return original, bytecode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", help="local game source containing smoothstep_f10")
    parser.add_argument(
        "command",
        nargs=argparse.REMAINDER,
        help="MicroPython command and optional runner arguments, after --",
    )
    args = parser.parse_args()
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    if not command:
        parser.error("provide a Viper-enabled MicroPython command after --")

    for value in CASES:
        check_int32_intermediates(value)

    viper_source, bytecode_source = extract_viper_function(args.source)
    cases = repr(CASES)
    program = (
        "import micropython\n"
        + viper_source
        + bytecode_source
        + f"for value in {cases}:\n"
        + f"    actual = {FUNCTION}(value)\n"
        + f"    expected = bytecode_{FUNCTION}(value)\n"
        + "    assert actual == expected, (value, actual, expected)\n"
    )
    result = subprocess.run(command + ["-c", program], check=False)
    if result.returncode != 0:
        return result.returncode
    print(
        f"{FUNCTION}: Viper and bytecode agree for {len(CASES)} inputs; "
        "checked intermediates fit signed 32-bit"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
