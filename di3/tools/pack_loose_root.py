"""Build a loose_root update ZIP for an existing CrabeLoader mod (Python 3.12+)."""
import argparse
from pathlib import Path
import re
import struct
from zipfile import ZipFile, ZIP_DEFLATED


def index(root):
    if not root.is_dir():
        raise ValueError(f"Expected an extracted folder: {root}")
    result = {}
    for path in root.rglob("*"):
        if path.is_symlink() or path.is_junction():
            raise ValueError(f"Unexpected link: {path}")
        if not path.is_file():
            continue
        name = path.relative_to(root).as_posix()
        key = name.lower()
        if key in result or "\\" in name or ":" in name:
            raise ValueError(f"Ambiguous archive path: {name}")
        result[key] = path
    return result


def identical(left, right):
    if left.stat().st_size != right.stat().st_size:
        return False
    with left.open("rb") as a, right.open("rb") as b:
        while True:
            chunk = a.read(1024 * 1024)
            if chunk != b.read(1024 * 1024):
                return False
            if not chunk:
                return True


def build(base, updated, output, mod):
    if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9_. -]*", mod) or mod.endswith((".", " ")):
        raise ValueError("Supply one mod folder name")
    base, updated, output = [p.resolve() for p in (base, updated, output)]
    if (base.is_relative_to(updated) or updated.is_relative_to(base)
            or output.is_relative_to(base) or output.is_relative_to(updated)):
        raise ValueError("Keep the two input folders and output ZIP separate")
    before, after = index(base), index(updated)
    for removed in sorted(before.keys() - after.keys()):
        print("Not removed by this patch:", removed)
    changed = []
    for key, path in sorted(after.items()):
        if key in before and identical(path, before[key]):
            continue
        size = path.stat().st_size
        if not 0 < size <= 256 * 1024 * 1024 or path.suffix.lower() in {".exe", ".asi", ".dll", ".zip"}:
            raise ValueError(f"Unsupported loose asset: {path}")
        if key.endswith(".mtb"):
            with path.open("rb") as stream:
                if size < 16 or stream.read(12) != struct.pack("<4sII", b"BNDL", 1, size):
                    raise ValueError(f"Expected a converted PC material bundle: {path}")
        changed.append(path)
    if not changed:
        print("No new or changed assets. No ZIP written.")
        return
    with ZipFile(output, "x", compression=ZIP_DEFLATED) as archive:
        for path in changed:
            archive.write(path, f"{mod}/loose_root/{path.relative_to(updated).as_posix()}")
    print(f"Packaged {len(changed)} of {len(after)} assets in {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("updated", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--mod", required=True)
    args = parser.parse_args()
    build(args.baseline, args.updated, args.output, args.mod)
