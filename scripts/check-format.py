#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
import argparse
from pathlib import Path
import shutil
import subprocess
root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--formatter", default="clang-format")
parser.add_argument("--fix", action="store_true")
parser.add_argument("--reference", type=Path, help="compare with another SDK's .clang-format; import with --fix")
args = parser.parse_args()
version = subprocess.check_output([args.formatter, "--version"], text=True).strip()
if not version.endswith("version 23.1.1"):
    parser.error(f"expected clang-format 23.1.1, got {version}")
if args.reference:
    local = root / ".clang-format"
    if args.reference.read_bytes() != local.read_bytes():
        if not args.fix:
            parser.error(f"format configuration differs from {args.reference}")
        shutil.copyfile(args.reference, local)
files = sorted(p for directory in ("include", "src", "port", "tests", "config", "examples")
               for p in (root / directory).rglob("*") if p.suffix in (".c", ".h", ".cpp"))
mode = ["-i"] if args.fix else ["--dry-run", "--Werror"]
subprocess.run([args.formatter, "--style=file", *mode, *map(str, files)], check=True)
print(f"format: PASS ({len(files)} files, {version})")
