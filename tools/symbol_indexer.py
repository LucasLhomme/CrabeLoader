#!/usr/bin/env python3
"""Index MSVC x86 PE32 RTTI metadata and VFTable candidates into JSON.

    python tools/symbol_indexer.py index --exe path/to/app.exe -o symbols.json
    python tools/symbol_indexer.py find --db symbols.json SampleClass --limit 20
    python tools/symbol_indexer.py find --db symbols.json 0x00002020
    python tools/symbol_indexer.py inspect --db symbols.json SampleClass --max-slots 32

Parses PE32 headers with full bounds checking, scans .data/.rdata for MSVC x86
TypeDescriptors (.?AV...@@ and .?AU...@@), links RTTICompleteObjectLocator
entries (signature == 0) in .rdata, and discovers VFTable pointers whose slots
point consecutively into .text. Pure Python standard library only.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
import pathlib
import re
import struct
import sys

SCHEMA_VERSION = 1

DOS_SIGNATURE = 0x5A4D  # "MZ"
PE_SIGNATURE = b"PE\x00\x00"
IMAGE_FILE_MACHINE_I386 = 0x014C
IMAGE_NT_OPTIONAL_HDR32_MAGIC = 0x010B

IMAGE_DOS_HEADER_SIZE = 0x40
IMAGE_FILE_HEADER_SIZE = 20
IMAGE_OPTIONAL_HEADER32_MIN_SIZE = 96
IMAGE_SECTION_HEADER_SIZE = 40

IMAGE_SCN_MEM_EXECUTE = 0x20000000

DEFAULT_FIND_LIMIT = 25
DEFAULT_MAX_SLOTS = 64
MAX_VFTABLE_SLOTS_SCAN = 4096
MAX_COL_OFFSET = 0x01000000  # 16 MiB sanity ceiling for object layout offset
MAX_TYPE_NAME_LEN = 512

# Matches MSVC x86 RTTI mangled class/struct names terminated by "@@\0".
TYPE_DESC_NAME_RE = re.compile(rb"\.\?A[VU](?:[^\x00]){1," + str(MAX_TYPE_NAME_LEN).encode("ascii") + rb"}?@@\x00")
HEX_QUERY_RE = re.compile(r"^(?:0[xX])?[0-9a-fA-F]+$")


class PEFormatError(ValueError):
    """Raised when an input file is not a valid, bounds-safe PE32 binary."""


@dataclass(frozen=True)
class PESection:
    """Bounds-checked metadata for one PE32 section."""

    name: str
    virtual_address: int
    virtual_size: int
    raw_offset: int
    raw_size: int
    characteristics: int

    @property
    def virtual_span(self) -> int:
        return self.virtual_size if self.virtual_size > 0 else self.raw_size

    @property
    def virtual_end(self) -> int:
        return self.virtual_address + self.virtual_span

    @property
    def is_executable(self) -> bool:
        return bool(self.characteristics & IMAGE_SCN_MEM_EXECUTE)


@dataclass(frozen=True)
class PE32Image:
    """Parsed PE32 image header and raw file bytes."""

    image_base: int
    size_of_image: int
    sections: tuple[PESection, ...]
    data: bytes

    def section_bytes(self, section: PESection) -> bytes:
        end = section.raw_offset + section.raw_size
        if section.raw_offset < 0 or end > len(self.data):
            raise PEFormatError(f"Section '{section.name}' raw range exceeds file size")
        return self.data[section.raw_offset:end]

    def text_sections(self) -> list[PESection]:
        return [
            sec for sec in self.sections
            if sec.name.lower().startswith(".text") or sec.is_executable
        ]

    def rdata_sections(self) -> list[PESection]:
        return [sec for sec in self.sections if sec.name.lower().startswith(".rdata")]

    def type_descriptor_sections(self) -> list[PESection]:
        return [
            sec for sec in self.sections
            if sec.name.lower().startswith(".rdata") or sec.name.lower().startswith(".data")
        ]


def _fmt_hex(value: int) -> str:
    return f"0x{value:08X}"


def _is_printable_ascii_name(raw_name: bytes) -> bool:
    for byte in raw_name:
        if byte <= 0x20 or byte >= 0x7F:
            return False
    return True


def demangle_rtti_name(mangled: str) -> str:
    """Convert common MSVC RTTI mangled names into readable class names."""
    if not (mangled.startswith(".?AV") or mangled.startswith(".?AU")) or not mangled.endswith("@@"):
        return mangled
    body = mangled[4:-2]
    if "@$" in body:
        return body
    parts = [part for part in body.split("@") if part]
    if not parts:
        return mangled
    return "::".join(reversed(parts))


def parse_pe32(data: bytes) -> PE32Image:
    """Parse IMAGE_DOS_HEADER, IMAGE_NT_HEADERS32, and section headers safely."""
    file_len = len(data)
    if file_len < IMAGE_DOS_HEADER_SIZE:
        raise PEFormatError("File is smaller than IMAGE_DOS_HEADER (64 bytes)")

    e_magic = struct.unpack_from("<H", data, 0)[0]
    if e_magic != DOS_SIGNATURE:
        raise PEFormatError(f"Invalid DOS signature: 0x{e_magic:04X} (expected 0x5A4D)")

    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if e_lfanew < IMAGE_DOS_HEADER_SIZE or e_lfanew + 4 + IMAGE_FILE_HEADER_SIZE > file_len:
        raise PEFormatError(f"Invalid e_lfanew offset: 0x{e_lfanew:X}")

    pe_sig = data[e_lfanew:e_lfanew + 4]
    if pe_sig != PE_SIGNATURE:
        raise PEFormatError("Invalid PE signature (expected PE\\0\\0)")

    file_hdr_off = e_lfanew + 4
    machine, num_sections, _, _, _, size_of_opt_hdr, _ = struct.unpack_from(
        "<HHIIIHH", data, file_hdr_off
    )
    if machine != IMAGE_FILE_MACHINE_I386:
        raise PEFormatError(f"Unsupported machine type: 0x{machine:04X} (expected PE32 x86 0x014C)")
    if num_sections == 0:
        raise PEFormatError("PE32 image contains zero sections")
    if size_of_opt_hdr < IMAGE_OPTIONAL_HEADER32_MIN_SIZE:
        raise PEFormatError(
            f"Optional header too small for PE32: {size_of_opt_hdr} bytes"
        )

    opt_off = file_hdr_off + IMAGE_FILE_HEADER_SIZE
    sec_table_off = opt_off + size_of_opt_hdr
    sec_table_end = sec_table_off + num_sections * IMAGE_SECTION_HEADER_SIZE
    if opt_off + size_of_opt_hdr > file_len:
        raise PEFormatError("IMAGE_OPTIONAL_HEADER32 extends past end of file")
    if sec_table_end > file_len:
        raise PEFormatError("Section header table extends past end of file")

    opt_magic = struct.unpack_from("<H", data, opt_off)[0]
    if opt_magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC:
        raise PEFormatError(
            f"Unsupported optional header magic: 0x{opt_magic:04X} (expected PE32 0x010B)"
        )

    image_base = struct.unpack_from("<I", data, opt_off + 28)[0]
    size_of_image = struct.unpack_from("<I", data, opt_off + 56)[0]

    sections: list[PESection] = []
    for idx in range(num_sections):
        off = sec_table_off + idx * IMAGE_SECTION_HEADER_SIZE
        raw_name, v_size, v_addr, raw_size, raw_off, _, _, _, _, chars = struct.unpack_from(
            "<8sIIIIIIHHI", data, off
        )
        name = raw_name.split(b"\x00", 1)[0].decode("ascii", errors="replace")
        if raw_size > 0:
            if raw_off > file_len or raw_off + raw_size > file_len:
                raise PEFormatError(
                    f"Section '{name}' raw data (0x{raw_off:X}+{raw_size}) exceeds file size ({file_len})"
                )
        sections.append(
            PESection(
                name=name,
                virtual_address=v_addr,
                virtual_size=v_size,
                raw_offset=raw_off,
                raw_size=raw_size,
                characteristics=chars,
            )
        )

    return PE32Image(
        image_base=image_base,
        size_of_image=size_of_image,
        sections=tuple(sections),
        data=data,
    )


def _in_ranges(value: int, ranges: list[tuple[int, int]]) -> bool:
    for start, end in ranges:
        if start <= value < end:
            return True
    return False


def _unpack_dwords(raw: bytes) -> tuple[int, ...]:
    count = len(raw) // 4
    if count <= 0:
        return ()
    return struct.unpack_from(f"<{count}I", raw, 0)


def index_pe32(pe: PE32Image, exe_name: str) -> dict[str, object]:
    """Scan a parsed PE32 image for RTTI TypeDescriptors, COLs, and VFTables."""
    image_base = pe.image_base

    # 1. Discover TypeDescriptors in .data and .rdata sections.
    td_va_to_entry: dict[int, tuple[int, str]] = {}
    for sec in pe.type_descriptor_sections():
        raw = pe.section_bytes(sec)
        for match in TYPE_DESC_NAME_RE.finditer(raw):
            name_off = match.start()
            # RTTI TypeDescriptor header precedes the mangled name by 8 bytes (pVFTable + spare).
            td_off = name_off - 8
            if td_off < 0:
                continue
            raw_mangled = match.group(0)[:-1]  # strip trailing NUL
            if not _is_printable_ascii_name(raw_mangled):
                continue
            mangled = raw_mangled.decode("ascii")
            td_rva = sec.virtual_address + td_off
            td_va = image_base + td_rva
            td_va_to_entry.setdefault(td_va, (td_rva, mangled))

    text_ranges = [
        (image_base + sec.virtual_address, image_base + sec.virtual_end)
        for sec in pe.text_sections()
        if sec.virtual_span > 0
    ]
    data_ranges = [
        (image_base + sec.virtual_address, image_base + sec.virtual_end)
        for sec in pe.type_descriptor_sections()
        if sec.virtual_span > 0
    ]

    # Pre-unpack .rdata sections once for both COL and VFTable scans.
    rdata_chunks: list[tuple[PESection, tuple[int, ...]]] = []
    for sec in pe.rdata_sections():
        if sec.raw_size < 4:
            continue
        raw = pe.section_bytes(sec)
        rdata_chunks.append((sec, _unpack_dwords(raw)))

    # 2. Link RTTICompleteObjectLocator structs (signature == 0) in .rdata.
    col_va_to_info: dict[int, dict[str, object]] = {}
    if td_va_to_entry:
        for sec, dwords in rdata_chunks:
            n_dwords = len(dwords)
            if n_dwords < 5:
                continue
            for idx in range(3, n_dwords - 1):
                p_td = dwords[idx]
                td_entry = td_va_to_entry.get(p_td)
                if td_entry is None:
                    continue
                sig_idx = idx - 3
                signature = dwords[sig_idx]
                if signature != 0:
                    continue
                obj_offset = dwords[sig_idx + 1]
                cd_offset = dwords[sig_idx + 2]
                p_chd = dwords[sig_idx + 4]
                if obj_offset > MAX_COL_OFFSET or cd_offset > MAX_COL_OFFSET:
                    continue
                if p_chd != 0 and not _in_ranges(p_chd, data_ranges):
                    continue
                col_rva = sec.virtual_address + sig_idx * 4
                col_va = image_base + col_rva
                td_rva, mangled = td_entry
                col_va_to_info[col_va] = {
                    "col_rva": col_rva,
                    "offset": obj_offset,
                    "cd_offset": cd_offset,
                    "td_rva": td_rva,
                    "mangled": mangled,
                }

    # 3. Locate VFTable candidates (COL_VA immediately before slot 0) with consecutive .text pointers.
    classes: dict[str, dict[str, object]] = {}
    for td_rva, mangled in sorted(td_va_to_entry.values(), key=lambda item: (item[1], item[0])):
        if mangled not in classes:
            classes[mangled] = {
                "name": demangle_rtti_name(mangled),
                "mangled_name": mangled,
                "type_descriptor_rva": _fmt_hex(td_rva),
                "vtables": [],
            }

    vtables: dict[str, dict[str, object]] = {}
    if col_va_to_info and text_ranges:
        for sec, dwords in rdata_chunks:
            n_dwords = len(dwords)
            for idx in range(n_dwords - 1):
                col_info = col_va_to_info.get(dwords[idx])
                if col_info is None:
                    continue
                slot_start = idx + 1
                slots: list[str] = []
                cursor = slot_start
                limit = min(n_dwords, slot_start + MAX_VFTABLE_SLOTS_SCAN)
                while cursor < limit:
                    ptr = dwords[cursor]
                    if not _in_ranges(ptr, text_ranges):
                        break
                    slots.append(_fmt_hex(ptr - image_base))
                    cursor += 1
                if not slots:
                    continue

                vftable_rva = sec.virtual_address + slot_start * 4
                vftable_key = _fmt_hex(vftable_rva)
                mangled = str(col_info["mangled"])
                col_rva_str = _fmt_hex(int(col_info["col_rva"]))
                obj_offset = int(col_info["offset"])
                cd_offset = int(col_info["cd_offset"])

                vt_for_class = {
                    "rva": vftable_key,
                    "col_rva": col_rva_str,
                    "offset": obj_offset,
                    "cd_offset": cd_offset,
                    "slot_count": len(slots),
                    "slots": slots,
                }
                classes[mangled]["vtables"].append(vt_for_class)
                vtables[vftable_key] = {
                    "class_name": classes[mangled]["name"],
                    "mangled_name": mangled,
                    "col_rva": col_rva_str,
                    "offset": obj_offset,
                    "slot_count": len(slots),
                    "slots": slots,
                }

    sections_out = [
        {
            "name": sec.name,
            "virtual_address": _fmt_hex(sec.virtual_address),
            "virtual_size": sec.virtual_size,
            "raw_offset": sec.raw_offset,
            "raw_size": sec.raw_size,
            "characteristics": _fmt_hex(sec.characteristics),
        }
        for sec in pe.sections
    ]

    return {
        "schema_version": SCHEMA_VERSION,
        "exe_name": exe_name,
        "image_base": _fmt_hex(image_base),
        "sections": sections_out,
        "classes": classes,
        "vtables": vtables,
    }


def _load_db(db_path: pathlib.Path) -> dict[str, object]:
    if not db_path.is_file():
        raise FileNotFoundError(f"Database file not found: {db_path}")
    data = json.loads(db_path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or "classes" not in data or "image_base" not in data:
        raise ValueError(f"Invalid symbol database format: {db_path}")
    return data


def _parse_int_hex(value: str) -> int:
    return int(value, 16)


def _format_class_line(entry: dict[str, object]) -> str:
    vtables = entry.get("vtables", [])
    vt_summary = ", ".join(
        f"{vt['rva']} ({vt['slot_count']} slot(s))" for vt in vtables
    ) if vtables else "no vtables"
    return (
        f"[CLASS] {entry['name']} ({entry['mangled_name']}) "
        f"td={entry['type_descriptor_rva']} | {vt_summary}"
    )


def find_symbols(
    db: dict[str, object],
    query: str,
    limit: int = DEFAULT_FIND_LIMIT,
) -> list[str]:
    """Search the JSON symbol DB by exact hex RVA/VA or case-insensitive substring."""
    if limit < 1:
        raise ValueError("--limit must be at least 1")

    classes: dict[str, dict[str, object]] = db["classes"]  # type: ignore[assignment]
    image_base = _parse_int_hex(str(db["image_base"]))
    results: list[str] = []

    target_rvas: set[int] = set()
    stripped = query.strip()
    is_prefixed_hex = stripped.lower().startswith("0x")
    if stripped and HEX_QUERY_RE.match(stripped):
        parsed = int(stripped, 16)
        target_rvas.add(parsed)
        if parsed >= image_base:
            target_rvas.add(parsed - image_base)

    # Exact RVA lookups first.
    if target_rvas:
        for mangled, entry in classes.items():
            td_rva = _parse_int_hex(str(entry["type_descriptor_rva"]))
            if td_rva in target_rvas:
                results.append(
                    f"[RVA] {_fmt_hex(td_rva)} type_descriptor -> "
                    f"{entry['name']} ({mangled})"
                )
            for vt in entry.get("vtables", []):
                col_rva = _parse_int_hex(str(vt["col_rva"]))
                vt_rva = _parse_int_hex(str(vt["rva"]))
                if col_rva in target_rvas:
                    results.append(
                        f"[RVA] {_fmt_hex(col_rva)} complete_object_locator -> "
                        f"{entry['name']} ({mangled}) vtable={vt['rva']}"
                    )
                if vt_rva in target_rvas:
                    results.append(
                        f"[RVA] {_fmt_hex(vt_rva)} vtable -> "
                        f"{entry['name']} ({mangled}) slots={vt['slot_count']}"
                    )
                for slot_idx, slot_hex in enumerate(vt.get("slots", [])):
                    slot_rva = _parse_int_hex(str(slot_hex))
                    if slot_rva in target_rvas:
                        results.append(
                            f"[RVA] {_fmt_hex(slot_rva)} vtable_slot[{slot_idx}] -> "
                            f"{entry['name']} ({mangled}) vtable={vt['rva']}"
                        )

    # Case-insensitive substring search (always run unless query was an explicit 0x... address).
    if not is_prefixed_hex:
        needle = stripped.lower()
        for mangled, entry in classes.items():
            name = str(entry["name"])
            if needle in name.lower() or needle in mangled.lower():
                results.append(_format_class_line(entry))

    return results[:limit]


def inspect_class(
    db: dict[str, object],
    class_name: str,
    max_slots: int = DEFAULT_MAX_SLOTS,
) -> list[str]:
    """Return formatted VFTable and slot details for a matching class."""
    if max_slots < 0:
        raise ValueError("--max-slots must be >= 0")

    classes: dict[str, dict[str, object]] = db["classes"]  # type: ignore[assignment]
    image_base = _parse_int_hex(str(db["image_base"]))
    target = class_name.strip()

    matches: list[dict[str, object]] = []
    if target in classes:
        matches.append(classes[target])
    else:
        exact_name = [
            entry for entry in classes.values()
            if str(entry["name"]) == target
        ]
        if exact_name:
            matches.extend(exact_name)
        else:
            target_lower = target.lower()
            matches.extend(
                entry for entry in classes.values()
                if str(entry["name"]).lower() == target_lower
                or str(entry["mangled_name"]).lower() == target_lower
            )

    if not matches:
        return []

    lines: list[str] = []
    for entry in matches:
        td_rva = _parse_int_hex(str(entry["type_descriptor_rva"]))
        lines.append(f"Class: {entry['name']}")
        lines.append(f"Mangled: {entry['mangled_name']}")
        lines.append(f"TypeDescriptor: {_fmt_hex(td_rva)} (VA {_fmt_hex(image_base + td_rva)})")
        vtables = entry.get("vtables", [])
        lines.append(f"VFTables: {len(vtables)}")
        for vt_idx, vt in enumerate(vtables):
            vt_rva = _parse_int_hex(str(vt["rva"]))
            col_rva = _parse_int_hex(str(vt["col_rva"]))
            slots = vt.get("slots", [])
            lines.append(
                f"  VFTable[{vt_idx}]: {_fmt_hex(vt_rva)} (VA {_fmt_hex(image_base + vt_rva)}) "
                f"col={_fmt_hex(col_rva)} offset=0x{int(vt['offset']):X} slots={len(slots)}"
            )
            shown = slots[:max_slots]
            for slot_idx, slot_hex in enumerate(shown):
                slot_rva = _parse_int_hex(str(slot_hex))
                lines.append(
                    f"    [{slot_idx:3d}] {_fmt_hex(slot_rva)} "
                    f"(VA {_fmt_hex(image_base + slot_rva)})"
                )
            omitted = len(slots) - len(shown)
            if omitted > 0:
                lines.append(f"    ... ({omitted} more slot(s) omitted)")
    return lines


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Index MSVC x86 PE32 RTTI metadata and VFTable candidates into JSON."
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    index_parser = subparsers.add_parser(
        "index", help="Parse a PE32 executable and write a compact JSON symbol cache."
    )
    index_parser.add_argument("--exe", required=True, help="Path to PE32 executable/DLL.")
    index_parser.add_argument(
        "-o", "--output", required=True, help="Output JSON database path."
    )

    find_parser = subparsers.add_parser(
        "find", help="Search the JSON database by substring or hex RVA/VA."
    )
    find_parser.add_argument("--db", required=True, help="Path to JSON symbol database.")
    find_parser.add_argument("query", help="Class name substring or hex RVA/VA.")
    find_parser.add_argument(
        "--limit",
        type=int,
        default=DEFAULT_FIND_LIMIT,
        help=f"Maximum number of results to print (default: {DEFAULT_FIND_LIMIT}).",
    )

    inspect_parser = subparsers.add_parser(
        "inspect", help="Display VFTable RVAs and slot addresses for a class."
    )
    inspect_parser.add_argument("--db", required=True, help="Path to JSON symbol database.")
    inspect_parser.add_argument("class_name", help="Demangled or mangled class name.")
    inspect_parser.add_argument(
        "--max-slots",
        type=int,
        default=DEFAULT_MAX_SLOTS,
        help=f"Maximum number of VFTable slots to print (default: {DEFAULT_MAX_SLOTS}).",
    )

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    try:
        if args.command == "index":
            exe_path = pathlib.Path(args.exe)
            if not exe_path.is_file():
                print(f"symbol_indexer: executable not found: {exe_path}", file=sys.stderr)
                return 2
            pe = parse_pe32(exe_path.read_bytes())
            db = index_pe32(pe, exe_name=exe_path.name)
            out_path = pathlib.Path(args.output)
            out_path.parent.mkdir(parents=True, exist_ok=True)
            out_path.write_text(
                json.dumps(db, separators=(",", ":")),
                encoding="utf-8",
            )
            num_classes = len(db["classes"])  # type: ignore[arg-type]
            num_vtables = len(db["vtables"])  # type: ignore[arg-type]
            print(
                f"Indexed {num_classes} class(es), {num_vtables} vtable(s) "
                f"from {exe_path.name} -> {out_path}"
            )
            return 0

        if args.command == "find":
            db = _load_db(pathlib.Path(args.db))
            matches = find_symbols(db, args.query, limit=args.limit)
            if not matches:
                print("No matches found.")
                return 0
            for line in matches:
                print(line)
            return 0

        if args.command == "inspect":
            db = _load_db(pathlib.Path(args.db))
            lines = inspect_class(db, args.class_name, max_slots=args.max_slots)
            if not lines:
                print(f"symbol_indexer: class not found: {args.class_name}", file=sys.stderr)
                return 1
            for line in lines:
                print(line)
            return 0

    except (PEFormatError, FileNotFoundError, ValueError, json.JSONDecodeError) as exc:
        print(f"symbol_indexer: {exc}", file=sys.stderr)
        return 2

    return 2


if __name__ == "__main__":
    sys.exit(main())
