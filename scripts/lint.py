#!/usr/bin/env python3
"""Run clang-tidy (.clang-tidy at the repo root) over CrabeLoader's own C++ sources.

    python scripts/lint.py                  # every project source file
    python scripts/lint.py src/domain tests # only files under these paths
    python scripts/lint.py --fix src/shared # apply clang-tidy's fixes (one file at a time)

Needs Visual Studio with the "C++ CMake tools" component, plus clang-tidy: the one from
VS's "C++ Clang tools" component, or else any clang-tidy on PATH (e.g. an LLVM install).
Configures the `lint` CMake preset (Ninja, x86, compile_commands.json) inside the
x86 developer environment, then runs one clang-tidy per translation unit.
Exit code 1 when clang-tidy reports anything.
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import pathlib
import shutil
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parent.parent
BUILD = REPO / "build" / "lint"
VSWHERE = (pathlib.Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"))
           / "Microsoft Visual Studio" / "Installer" / "vswhere.exe")
# Clang tools ship in several components; clang-tidy.exe is checked for directly instead.
VS_COMPONENT = "Microsoft.VisualStudio.Component.VC.CMake.Project"


def visual_studio() -> pathlib.Path:
    out = subprocess.run([str(VSWHERE), "-latest", "-products", "*", "-requires", VS_COMPONENT,
                          "-property", "installationPath"], capture_output=True, text=True, check=True)
    if not out.stdout.strip():
        sys.exit("lint: no Visual Studio with the C++ CMake tools component")
    return pathlib.Path(out.stdout.splitlines()[0])


def x86_dev_env(vs: pathlib.Path) -> dict[str, str]:
    vcvars = vs / "VC" / "Auxiliary" / "Build" / "vcvarsall.bat"
    out = subprocess.run(f'"{vcvars}" x86 >nul && set', shell=True, capture_output=True, text=True, check=True)
    return dict(line.split("=", 1) for line in out.stdout.splitlines() if "=" in line and not line.startswith("="))


def translation_units(filters: list[pathlib.Path]) -> list[pathlib.Path]:
    entries = json.loads((BUILD / "compile_commands.json").read_text(encoding="utf-8"))
    units: dict[pathlib.Path, None] = {}
    for entry in entries:
        path = pathlib.Path(entry["directory"], entry["file"]).resolve()
        if not path.is_relative_to(REPO) or path.is_relative_to(REPO / "build"):
            continue  # FetchContent sources (build/lint/_deps) are not ours to lint
        if filters and not any(path.is_relative_to(f) for f in filters):
            continue
        units[path] = None  # tests recompile src/ files: lint each file once
    return sorted(units)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("paths", nargs="*", help="limit to files under these paths")
    parser.add_argument("--fix", action="store_true", help="apply fixes (runs serially to avoid clashing edits)")
    parser.add_argument("--no-configure", action="store_true", help="reuse build/lint as it is")
    args = parser.parse_args()

    vs = visual_studio()
    tidy = vs / "VC" / "Tools" / "Llvm" / "x64" / "bin" / "clang-tidy.exe"
    if not tidy.is_file():
        on_path = shutil.which("clang-tidy")
        if not on_path:
            sys.exit("lint: no clang-tidy, install VS's C++ Clang tools component or LLVM")
        tidy = pathlib.Path(on_path)
    env = x86_dev_env(vs)
    if not args.no_configure:
        subprocess.run(["cmake", "--preset", "lint"], cwd=REPO, env=env, check=True, stdout=subprocess.DEVNULL)
        # The only header generated at build time rather than configure time.
        subprocess.run(["cmake", "--build", str(BUILD), "--target", "generate_cli_api_def"],
                       cwd=REPO, env=env, check=True, stdout=subprocess.DEVNULL)

    units = translation_units([pathlib.Path(p).resolve() for p in args.paths])
    if not units:
        sys.exit("lint: no translation unit matches the given paths")

    # cl.exe compile commands carry no target; without this clang assumes x64 and
    # every static_assert on a 32-bit game struct layout fails. The UCRT offsetof is a
    # reinterpret_cast that clang refuses in a constant expression unless told otherwise.
    cmd = [str(tidy), "-p", str(BUILD), "--quiet", "--extra-arg-before=--target=i686-pc-windows-msvc",
           "--extra-arg=-D_CRT_USE_BUILTIN_OFFSETOF"]
    if args.fix:
        cmd.append("--fix")

    def run(unit: pathlib.Path) -> tuple[pathlib.Path, subprocess.CompletedProcess[str]]:
        return unit, subprocess.run([*cmd, str(unit)], cwd=REPO, env=env, capture_output=True, text=True,
                                    encoding="utf-8", errors="replace")

    workers = 1 if args.fix else (os.cpu_count() or 4)
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
        for done, (unit, result) in enumerate(pool.map(run, units), start=1):
            report = result.stdout.strip()
            if result.returncode != 0 and not report:
                report = result.stderr.strip()
            print(f"[{done}/{len(units)}] {unit.relative_to(REPO).as_posix()}", file=sys.stderr)
            if report:
                failed += 1
                print(report, flush=True)
    print(f"lint: {failed} of {len(units)} file(s) with findings", file=sys.stderr)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
