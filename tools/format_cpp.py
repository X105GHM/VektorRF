"""Apply the project clang-format style and align conditional directives with C++ scopes."""

import argparse
import os
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONDITIONAL = re.compile(r"#\s*(if|ifdef|ifndef|elif|else|endif)\b")
RAW_STRING = re.compile(r'\b(?:u8|u|U|L)?R"([^\s()\\]{0,16})\(')


def find_formatter():
    for name in ("clang-format-20", "clang-format"):
        if path := shutil.which(name):
            return path
    if os.name == "nt":
        installer = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer"
        finder = installer / "vswhere.exe"
        if finder.exists():
            paths = subprocess.check_output(
                [
                    finder,
                    "-latest",
                    "-products",
                    "*",
                    "-utf8",
                    "-find",
                    r"VC\Tools\Llvm\x64\bin\clang-format.exe",
                ],
                encoding="utf-8",
            ).splitlines()
            if paths:
                return paths[0]
    raise SystemExit("Install clang-format 20 or pass --clang-format PATH")


def indent_conditionals(text):
    # clang-format indents nested directives relative to column zero, ignoring C++ scopes.
    lines = text.splitlines(keepends=True)
    scopes = []
    raw_end = None
    for i, line in enumerate(lines):
        if raw_end:
            if raw_end in line:
                raw_end = None
            continue
        if start := RAW_STRING.search(line):
            end = ")" + start[1] + '"'
            if end not in line[start.end() :]:
                raw_end = end

        body = line.lstrip(" ")
        if match := CONDITIONAL.match(body):
            kind = match[1]
            if kind in ("if", "ifdef", "ifndef"):
                # The first branch starts at the surrounding statement's indentation.
                first = next(
                    (s for s in lines[i + 1 :] if s.strip() and not CONDITIONAL.match(s.lstrip())),
                    "",
                )
                width = (
                    len(first) - len(first.lstrip(" ")) if not first.lstrip().startswith("#") else 0
                )
                scopes.append(" " * width + "    " * len(scopes))
            lines[i] = scopes[-1] + body
            if kind == "endif":
                scopes.pop()
        elif scopes and body.strip() and not body.startswith("#"):
            # Never add spaces to the continuation of an escaped literal or macro.
            if not lines[i - 1].rstrip().endswith("\\"):
                lines[i] = "    " * len(scopes) + line
    return "".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang-format", metavar="PATH")
    parser.add_argument(
        "--check", action="store_true", help="Report unformatted files without writing"
    )
    parser.add_argument("files", nargs="*", type=Path)
    args = parser.parse_args()
    formatter = args.clang_format or find_formatter()
    files = args.files or [
        path
        for folder in ("src", "tests", "benchmarks", "packaging")
        for path in sorted((ROOT / folder).rglob("*"))
        if path.suffix in {".cpp", ".h", ".c"}
    ]
    changed = False
    for path in files:
        formatted = subprocess.check_output([formatter, "--style=file", str(path)])
        result = indent_conditionals(formatted.decode("utf-8").replace("\r\n", "\n"))
        if result != path.read_text(encoding="utf-8"):
            changed = True
            if args.check:
                print(path)
            else:
                path.write_bytes(result.encode("utf-8"))
    return int(args.check and changed)


if __name__ == "__main__":
    raise SystemExit(main())
