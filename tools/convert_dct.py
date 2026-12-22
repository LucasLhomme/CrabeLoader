#!/usr/bin/env python3
"""Convert console DCT localization dictionaries (v0x3000) to PC Win32 (v0x2000).

    python tools/convert_dct.py input.dct -o output.dct
    python tools/convert_dct.py input.dct --in-place
    python tools/convert_dct.py input.dct -o output.dct --no-remap-buttons
    python tools/convert_dct.py input.dct -o output.dct --strict
    python tools/convert_dct.py --batch-dir path/to/lang

Console DCT dictionaries use a 24-byte header (<IIIIii) and 8-byte hash table
entries (<Ii: hash, text_off). PC Win32 DCT dictionaries use a 32-byte header
(<IIIIiiii, tbl_off=19) and 12-byte hash table entries (<Iii: hash, text_off,
meta_off). Empty (0, 0) slots are preserved as (0, 0, 0) so linear probing
always terminates. Pure Python standard library with zero external dependencies.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import os
import pathlib
import re
import struct
import sys
import tempfile
from typing import Sequence
import warnings

DCT_MAGIC = 0x54434944  # "DICT" little-endian
DCT_VER_PC = 0x2000
DCT_VER_CONSOLE = 0x3000

HEADER_CONSOLE_FMT = "<IIIIii"
HEADER_CONSOLE_SIZE = struct.calcsize(HEADER_CONSOLE_FMT)  # 24 bytes
HEADER_PC_FMT = "<IIIIiiii"
HEADER_PC_SIZE = struct.calcsize(HEADER_PC_FMT)  # 32 bytes

ENTRY_CONSOLE_FMT = "<Ii"
ENTRY_CONSOLE_SIZE = struct.calcsize(ENTRY_CONSOLE_FMT)  # 8 bytes
ENTRY_PC_FMT = "<Iii"
ENTRY_PC_SIZE = struct.calcsize(ENTRY_PC_FMT)  # 12 bytes

# Relative offsets in DCT headers and entries are measured from one byte past
# the start of the 4-byte offset field (field_pos + 1):
#   header tbl_off is at byte 12 -> table starts at 13 + tbl_off
#   entry text_off is at pos + 4 -> string starts at pos + 5 + text_off
TBL_OFF_BASE = 13
ENTRY_TEXT_OFF_DELTA = 5
PC_TBL_OFF = HEADER_PC_SIZE - TBL_OFF_BASE  # 19

BUTTON_TAG_MAP: dict[str, str] = {
    "Cross": "A",
    "Circle": "B",
    "Square": "X",
    "Triangle": "Y",
    "L1": "LB",
    "R1": "RB",
    "L2": "LT",
    "R2": "RT",
    "L3": "LS",
    "R3": "RS",
    "Options": "Start",
    "Share": "Back",
    "touchPad": "Back",
    "Touchpad": "Back",
    "TouchPad": "Back",
}

_BUTTON_TAG_RE = re.compile(
    r"cbi_button("
    + "|".join(sorted(BUTTON_TAG_MAP, key=len, reverse=True))
    + r")(?![A-Za-z0-9])"
)


@dataclass(frozen=True)
class ConversionStats:
    """Summary metrics produced by converting a single DCT dictionary."""

    source_version: int
    target_version: int
    table_size: int
    entry_count: int
    empty_slots: int
    unique_strings: int
    remapped_tags: int
    unchanged: bool


def remap_button_tags(text: str) -> tuple[str, int]:
    """Remap console cbi_button* glyph tags to Xbox/PC equivalents in one pass."""
    return _BUTTON_TAG_RE.subn(lambda match: f"cbi_button{BUTTON_TAG_MAP[match.group(1)]}", text)


def _check_empty_slots(empty_slots: int, *, strict: bool) -> None:
    if empty_slots > 0:
        return
    message = (
        "Converted DCT hash table contains zero empty (0, 0, 0) slots; "
        "linear probe lookup will hang at runtime"
    )
    if strict:
        raise ValueError(message)
    warnings.warn(message, UserWarning, stacklevel=3)


def _inspect_pc_stats(buf: bytes, size: int, tbl_off: int) -> tuple[int, int]:
    tbl_start = TBL_OFF_BASE + tbl_off
    if size <= 0 or tbl_start < HEADER_PC_SIZE:
        return 0, 0
    if tbl_start + size * ENTRY_PC_SIZE > len(buf):
        return 0, 0
    empty_slots = 0
    for i in range(size):
        key_hash, text_off, meta_off = struct.unpack_from(
            ENTRY_PC_FMT, buf, tbl_start + i * ENTRY_PC_SIZE
        )
        if key_hash == 0 and text_off == 0 and meta_off == 0:
            empty_slots += 1
    return size - empty_slots, empty_slots


def convert_dct_bytes(
    data: bytes | bytearray | memoryview,
    *,
    remap_buttons: bool = True,
    strict: bool = False,
) -> tuple[bytes, ConversionStats]:
    """Convert console DCT v0x3000 bytes into PC Win32 DCT v0x2000 bytes.

    DCT v0x2000 inputs are returned unchanged (idempotent). Raises ValueError
    on truncated headers/tables, bad magic, unsupported versions, malformed
    hash-zero entries, invalid UTF-8, or out-of-range string offsets.
    """
    buf = bytes(data)
    if len(buf) < HEADER_CONSOLE_SIZE:
        raise ValueError(
            f"Truncated DCT header: expected at least {HEADER_CONSOLE_SIZE} bytes, got {len(buf)}"
        )

    magic, ver, seed, tbl_off, size, kcase = struct.unpack_from(HEADER_CONSOLE_FMT, buf, 0)
    if magic != DCT_MAGIC:
        raise ValueError(f"Invalid DCT magic 0x{magic:08X} (expected 0x{DCT_MAGIC:08X})")

    if ver == DCT_VER_PC:
        if len(buf) < HEADER_PC_SIZE:
            raise ValueError(
                f"Truncated PC DCT header: expected at least {HEADER_PC_SIZE} bytes, got {len(buf)}"
            )
        entry_count, empty_slots = _inspect_pc_stats(buf, size, tbl_off)
        return buf, ConversionStats(
            source_version=DCT_VER_PC,
            target_version=DCT_VER_PC,
            table_size=max(size, 0),
            entry_count=entry_count,
            empty_slots=empty_slots,
            unique_strings=0,
            remapped_tags=0,
            unchanged=True,
        )

    if ver != DCT_VER_CONSOLE:
        raise ValueError(
            f"Unsupported DCT version 0x{ver:X} "
            f"(supported: 0x{DCT_VER_PC:X}, 0x{DCT_VER_CONSOLE:X})"
        )

    if size <= 0:
        raise ValueError(f"Invalid DCT hash table size {size} (must be > 0)")

    in_tbl_start = TBL_OFF_BASE + tbl_off
    if in_tbl_start < HEADER_CONSOLE_SIZE:
        raise ValueError(
            f"Invalid DCT table offset {tbl_off}: table starts at byte {in_tbl_start}, "
            f"before header end ({HEADER_CONSOLE_SIZE})"
        )

    in_pool_start = in_tbl_start + size * ENTRY_CONSOLE_SIZE
    if in_pool_start > len(buf):
        raise ValueError(
            f"Truncated DCT hash table: requires {in_pool_start} bytes, got {len(buf)}"
        )

    slots: list[tuple[int, bytes] | None] = []
    empty_slots = 0
    remapped_tags = 0

    for i in range(size):
        entry_pos = in_tbl_start + i * ENTRY_CONSOLE_SIZE
        key_hash, text_off = struct.unpack_from(ENTRY_CONSOLE_FMT, buf, entry_pos)

        if key_hash == 0 and text_off == 0:
            slots.append(None)
            empty_slots += 1
            continue

        if key_hash == 0:
            raise ValueError(f"Slot {i} has hash 0 with non-zero text offset {text_off}")

        str_addr = entry_pos + ENTRY_TEXT_OFF_DELTA + text_off
        if str_addr < in_pool_start or str_addr >= len(buf):
            raise ValueError(
                f"Slot {i} (hash 0x{key_hash:08X}) text offset {text_off} resolves out of range "
                f"({str_addr}; string pool is [{in_pool_start}, {len(buf)}))"
            )

        nul_pos = buf.find(b"\x00", str_addr)
        if nul_pos < 0:
            raise ValueError(
                f"Slot {i} (hash 0x{key_hash:08X}) string at byte {str_addr} is missing NUL terminator"
            )

        raw_text = buf[str_addr:nul_pos]
        try:
            text = raw_text.decode("utf-8")
        except UnicodeDecodeError as exc:
            raise ValueError(
                f"Slot {i} (hash 0x{key_hash:08X}) contains invalid UTF-8: {exc}"
            ) from exc

        if remap_buttons:
            text, count = remap_button_tags(text)
            remapped_tags += count

        slots.append((key_hash, text.encode("utf-8") + b"\x00"))

    _check_empty_slots(empty_slots, strict=strict)

    out_pool_start = HEADER_PC_SIZE + size * ENTRY_PC_SIZE
    string_pool = bytearray()
    string_offsets: dict[bytes, int] = {}
    out_table = bytearray()

    for i, slot in enumerate(slots):
        if slot is None:
            out_table.extend(struct.pack(ENTRY_PC_FMT, 0, 0, 0))
            continue

        key_hash, encoded = slot
        str_pos = string_offsets.get(encoded)
        if str_pos is None:
            str_pos = out_pool_start + len(string_pool)
            string_offsets[encoded] = str_pos
            string_pool.extend(encoded)

        out_entry_pos = HEADER_PC_SIZE + i * ENTRY_PC_SIZE
        rel_off = str_pos - (out_entry_pos + ENTRY_TEXT_OFF_DELTA)
        out_table.extend(struct.pack(ENTRY_PC_FMT, key_hash, rel_off, 0))

    header = struct.pack(
        HEADER_PC_FMT,
        DCT_MAGIC,
        DCT_VER_PC,
        seed,
        PC_TBL_OFF,
        size,
        kcase,
        0,
        0,
    )
    output = header + bytes(out_table) + bytes(string_pool)
    stats = ConversionStats(
        source_version=DCT_VER_CONSOLE,
        target_version=DCT_VER_PC,
        table_size=size,
        entry_count=size - empty_slots,
        empty_slots=empty_slots,
        unique_strings=len(string_offsets),
        remapped_tags=remapped_tags,
        unchanged=False,
    )
    return output, stats


def _write_atomic(path: pathlib.Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", suffix=".tmp", dir=str(path.parent))
    try:
        with os.fdopen(fd, "wb") as handle:
            handle.write(data)
        os.replace(tmp_name, path)
    except Exception:
        try:
            os.unlink(tmp_name)
        except OSError:
            pass
        raise


def convert_dct_file(
    input_path: pathlib.Path,
    output_path: pathlib.Path,
    *,
    remap_buttons: bool = True,
    strict: bool = False,
) -> ConversionStats:
    """Read a DCT file, convert it if needed, and write the result atomically."""
    raw = input_path.read_bytes()
    converted, stats = convert_dct_bytes(raw, remap_buttons=remap_buttons, strict=strict)
    if stats.unchanged and input_path.resolve() == output_path.resolve():
        return stats
    _write_atomic(output_path, converted)
    return stats


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Convert console DCT dictionaries (0x3000) to PC Win32 format (0x2000)."
    )
    parser.add_argument(
        "input",
        nargs="?",
        type=pathlib.Path,
        help="Input .dct file path (omit when using --batch-dir).",
    )
    out_group = parser.add_mutually_exclusive_group()
    out_group.add_argument(
        "-o",
        "--output",
        type=pathlib.Path,
        help="Output .dct file path (or output root directory with --batch-dir).",
    )
    out_group.add_argument(
        "--in-place",
        action="store_true",
        help="Overwrite input file(s) in place after successful conversion.",
    )
    parser.add_argument(
        "--batch-dir",
        type=pathlib.Path,
        help="Recursively convert all .dct files found under this directory.",
    )
    remap_group = parser.add_mutually_exclusive_group()
    remap_group.add_argument(
        "--remap-buttons",
        dest="remap_buttons",
        action="store_true",
        default=True,
        help="Remap console cbi_button* glyph tags to Xbox/PC equivalents (default).",
    )
    remap_group.add_argument(
        "--no-remap-buttons",
        dest="remap_buttons",
        action="store_false",
        help="Leave cbi_button* glyph tags unchanged.",
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Fail instead of warning when a converted table has zero empty slots.",
    )
    return parser


def _emit_captured_warnings(caught: list[warnings.WarningMessage], label: str) -> None:
    for item in caught:
        print(f"WARNING: {label}: {item.message}", file=sys.stderr)


def _run_batch(args: argparse.Namespace) -> int:
    batch_dir: pathlib.Path = args.batch_dir
    if not batch_dir.is_dir():
        print(f"ERROR: batch directory does not exist: {batch_dir}", file=sys.stderr)
        return 1

    files = sorted(p for p in batch_dir.rglob("*") if p.is_file() and p.suffix.lower() == ".dct")
    if not files:
        print(f"WARNING: no .dct files found under {batch_dir}", file=sys.stderr)
        return 0

    converted_count = 0
    unchanged_count = 0
    error_count = 0

    for src in files:
        dst = args.output / src.relative_to(batch_dir) if args.output is not None else src
        try:
            with warnings.catch_warnings(record=True) as caught:
                warnings.simplefilter("always")
                stats = convert_dct_file(
                    src,
                    dst,
                    remap_buttons=args.remap_buttons,
                    strict=args.strict,
                )
            _emit_captured_warnings(caught, str(src))
        except (OSError, ValueError) as exc:
            error_count += 1
            print(f"ERROR: {src}: {exc}", file=sys.stderr)
            continue

        if stats.unchanged:
            unchanged_count += 1
        else:
            converted_count += 1

    print(
        f"Batch complete: {converted_count} converted, "
        f"{unchanged_count} unchanged, {error_count} failed"
    )
    return 1 if error_count else 0


def main(argv: Sequence[str] | None = None) -> int:
    parser = _build_parser()
    args = parser.parse_args(argv)

    if args.batch_dir is not None:
        if args.input is not None:
            parser.error("positional input cannot be combined with --batch-dir")
        return _run_batch(args)

    if args.input is None:
        parser.error("input .dct file is required (or specify --batch-dir)")
    if args.in_place:
        output_path = args.input
    elif args.output is not None:
        output_path = args.output
    else:
        parser.error("specify -o/--output or --in-place")

    if not args.input.is_file():
        print(f"ERROR: input file not found: {args.input}", file=sys.stderr)
        return 1

    try:
        with warnings.catch_warnings(record=True) as caught:
            warnings.simplefilter("always")
            stats = convert_dct_file(
                args.input,
                output_path,
                remap_buttons=args.remap_buttons,
                strict=args.strict,
            )
        _emit_captured_warnings(caught, str(args.input))
    except (OSError, ValueError) as exc:
        print(f"ERROR: {args.input}: {exc}", file=sys.stderr)
        return 1

    if stats.unchanged:
        print(f"Unchanged (already v0x{stats.source_version:X}): {output_path}")
    else:
        print(
            f"Converted {args.input} -> {output_path} "
            f"(slots={stats.table_size}, entries={stats.entry_count}, "
            f"empty={stats.empty_slots}, remapped_tags={stats.remapped_tags})"
        )
    return 0


if __name__ == "__main__":
    sys.exit(main())
