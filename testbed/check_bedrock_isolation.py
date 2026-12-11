#!/usr/bin/env python3
"""Fail when src/bedrock depends on the binding layer.

Two checks over the engine source tree given as argv[1]:
  1. no line under bedrock/ mentions a bindings/ path;
  2. no symbol that bedrock/ declares with a bare `extern` is defined under
     bindings/ (an include-free way to reach the same dependency).
"""
import pathlib
import re
import sys

SOURCE_SUFFIXES = {".c", ".cpp", ".m", ".mm", ".h"}
EXTERN_DECL = re.compile(r'^\s*extern\s+(?!"C")[^;{]*?\b([A-Za-z_]\w*)\s*(?:\(|\[|;|=)')


def defined_in(text, name):
    function = re.compile(
        rf"^(?!\s|extern\b|typedef\b|return\b)[A-Za-z_][\w \t\*]*\b{name}\s*\("
        rf"(?:[^()]*\)\s*(?:\{{|$)|[^;)]*$)", re.M)
    variable = re.compile(
        rf"^(?!\s|extern\b|static\b|typedef\b|return\b)[A-Za-z_][\w \t\*]*\b{name}\s*(?:=|;|\[)", re.M)
    return function.search(text) or variable.search(text)


def main():
    src = pathlib.Path(sys.argv[1])
    problems = []
    externs = {}
    for path in sorted((src / "bedrock").rglob("*")):
        if not path.is_file():
            continue
        lines = path.read_text("utf-8", errors="replace").splitlines()
        for number, line in enumerate(lines, 1):
            if "bindings/" in line:
                problems.append(f"{path}:{number}: mentions bindings/: {line.strip()}")
            if path.suffix in SOURCE_SUFFIXES:
                match = EXTERN_DECL.match(line)
                if match:
                    externs.setdefault(match.group(1), f"{path}:{number}")
    for path in sorted((src / "bindings").rglob("*")):
        if not path.is_file() or path.suffix not in SOURCE_SUFFIXES - {".h"}:
            continue
        text = path.read_text("utf-8", errors="replace")
        for name, where in externs.items():
            if defined_in(text, name):
                problems.append(f"{where}: extern {name} is defined in {path}")
    if problems:
        print("bedrock depends on the binding layer:\n" + "\n".join(problems), file=sys.stderr)
        return 1
    print(f"[bedrock-isolation] OK ({len(externs)} extern symbols checked)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
