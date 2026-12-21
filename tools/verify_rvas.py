#!/usr/bin/env python3
"""Verify engine RVAs in src/domain/game_profile.cpp and docs/rva_reference.md.

    python tools/verify_rvas.py                     # offline consistency checks
    python tools/verify_rvas.py --exe <path.exe>    # also verify against PE sections

Offline mode validates RVA formatting, summary counts, build metadata parity,
duplicate RVAs/symbols, base-subtracted (-0x400000) mismatches against
src/domain/game_profile.cpp, note-level alias/offset consistency, and checks
for accidentally committed local filesystem paths.

When --exe is supplied, a pure-stdlib PE parser verifies that every non-offset
RVA falls inside a valid section of the supplied DisneyInfinity3.exe, matches
the declared section column in docs/rva_reference.md, and places code entries
inside an executable section. The executable is only read, never launched.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import pathlib
import re
import struct
import sys

DEFAULT_IMAGE_BASE = 0x00400000

DOS_MAGIC = 0x5A4D
PE_SIGNATURE = 0x00004550
OPT_MAGIC_PE32 = 0x010B
OPT_MAGIC_PE32PLUS = 0x020B
IMAGE_SCN_MEM_EXECUTE = 0x20000000

GAME_PROFILE_REL = pathlib.Path("src/domain/game_profile.cpp")
RVA_DOC_REL = pathlib.Path("docs/rva_reference.md")

# Generic patterns that indicate a leaked local path or private file URI.
FORBIDDEN_PATTERNS: tuple[tuple[str, re.Pattern[str]], ...] = (
    ("windows drive path", re.compile(r"(?<![A-Za-z0-9_])[A-Za-z]:[\\/]")),
    ("file URI", re.compile(r"\bfile://", re.IGNORECASE)),
    ("UNC path", re.compile(r"\\\\[A-Za-z0-9_.-]+\\[A-Za-z0-9_.$ -]+")),
    ("Unix home path", re.compile(r"(?<![A-Za-z0-9_])/(?:Users|home)/[A-Za-z0-9_.-]+")),
)

DOC_ROW_RE = re.compile(
    r"^\|\s*`([^`]+)`\s*\|\s*`(0x[0-9A-Fa-f]+)`\s*\|\s*`([^`]+)`\s*\|\s*(.*?)\s*\|$"
)
DOC_SECTION_RE = re.compile(r"^##\s+(.*?)\s+\((\d+)\)\s*$")
DOC_TOTAL_RE = re.compile(r"^-\s+\*\*Unique verified RVAs\*\*:\s*`(\d+)`\s*$")
DOC_TIMESTAMP_RE = re.compile(r"TimeDateStamp\s*=\s*(0x[0-9A-Fa-f]+)")
DOC_IMAGE_BASE_RE = re.compile(r"ImageBase\s+`(0x[0-9A-Fa-f]+)`")
NOTE_OFFSET_EXPR_RE = re.compile(r"\((0x[0-9A-Fa-f]+)\)\s*\+\s*[A-Za-z0-9_]+\s*\((0x[0-9A-Fa-f]+)\)")

PROFILE_ARRAY_RE = re.compile(
    r"constexpr\s+crabe::domain::(?:SymbolRva|PatchSite)\s+(k[A-Za-z0-9_]+)\[\]\s*=\s*\{(.*?)\};",
    re.DOTALL,
)
PROFILE_ENTRY_RE = re.compile(r'\{\s*"([^"]+)"\s*,\s*(0x[0-9A-Fa-f]+)')
PROFILE_FIELD_RE = re.compile(r"\.(timeDateStamp|sizeOfImage|checkSum)\s*=\s*(0x[0-9A-Fa-f]+)")

# Placeholder label used in docs/rva_reference.md for unnamed addresses.
PLACEHOLDER_SYMBOLS = {"at<...>()"}


@dataclass(frozen=True)
class ProfileEntry:
    table: str
    name: str
    rva: int
    line: int


@dataclass(frozen=True)
class DocEntry:
    line: int
    section_title: str
    symbol: str
    rva: int
    section: str
    note: str

    @property
    def is_struct_offset(self) -> bool:
        return "struct offset" in self.note.lower()


@dataclass(frozen=True)
class PeSection:
    name: str
    virtual_address: int
    virtual_size: int
    raw_offset: int
    raw_size: int
    characteristics: int

    @property
    def span_size(self) -> int:
        return max(self.virtual_size, self.raw_size)

    @property
    def is_executable(self) -> bool:
        return bool(self.characteristics & IMAGE_SCN_MEM_EXECUTE)

    def contains(self, rva: int) -> bool:
        return self.virtual_address <= rva < self.virtual_address + self.span_size


@dataclass(frozen=True)
class PeImageInfo:
    time_date_stamp: int
    image_base: int
    size_of_image: int
    sections: tuple[PeSection, ...]

    def find_section(self, rva: int) -> PeSection | None:
        for sec in self.sections:
            if sec.contains(rva):
                return sec
        return None


def parse_pe_headers(exe_path: pathlib.Path) -> PeImageInfo:
    """Parse PE32/PE32+ identity fields and section headers using stdlib only."""
    with exe_path.open("rb") as fh:
        dos = fh.read(0x40)
        if len(dos) < 0x40:
            raise ValueError(f"{exe_path}: file too small for DOS header")
        if struct.unpack_from("<H", dos, 0x00)[0] != DOS_MAGIC:
            raise ValueError(f"{exe_path}: missing MZ signature")

        lfanew = struct.unpack_from("<I", dos, 0x3C)[0]
        fh.seek(lfanew)
        pe_hdr = fh.read(24)
        if len(pe_hdr) < 24:
            raise ValueError(f"{exe_path}: truncated PE header")
        if struct.unpack_from("<I", pe_hdr, 0)[0] != PE_SIGNATURE:
            raise ValueError(f"{exe_path}: missing PE signature")

        num_sections = struct.unpack_from("<H", pe_hdr, 6)[0]
        time_date_stamp = struct.unpack_from("<I", pe_hdr, 8)[0]
        opt_size = struct.unpack_from("<H", pe_hdr, 20)[0]

        opt = fh.read(opt_size)
        if len(opt) < opt_size or opt_size < 60:
            raise ValueError(f"{exe_path}: truncated optional header")
        magic = struct.unpack_from("<H", opt, 0)[0]
        if magic == OPT_MAGIC_PE32:
            image_base = struct.unpack_from("<I", opt, 28)[0]
        elif magic == OPT_MAGIC_PE32PLUS:
            image_base = struct.unpack_from("<Q", opt, 24)[0]
        else:
            raise ValueError(f"{exe_path}: unsupported optional header magic 0x{magic:X}")
        size_of_image = struct.unpack_from("<I", opt, 56)[0]

        sec_table = fh.read(num_sections * 40)
        if len(sec_table) < num_sections * 40:
            raise ValueError(f"{exe_path}: truncated section table")

    sections: list[PeSection] = []
    for idx in range(num_sections):
        off = idx * 40
        raw_name = sec_table[off : off + 8].split(b"\x00", 1)[0]
        name = raw_name.decode("ascii", errors="replace")
        vsize, vaddr, rsize, raddr, _, _, _, _, chars = struct.unpack_from(
            "<IIIIIIHHI", sec_table, off + 8
        )
        sections.append(
            PeSection(
                name=name,
                virtual_address=vaddr,
                virtual_size=vsize,
                raw_offset=raddr,
                raw_size=rsize,
                characteristics=chars,
            )
        )

    return PeImageInfo(
        time_date_stamp=time_date_stamp,
        image_base=image_base,
        size_of_image=size_of_image,
        sections=tuple(sections),
    )


def parse_game_profile(path: pathlib.Path) -> tuple[dict[str, int], list[ProfileEntry]]:
    """Extract profile PE metadata and all RVA tables from game_profile.cpp."""
    text = path.read_text(encoding="utf-8")
    meta: dict[str, int] = {}
    for m in PROFILE_FIELD_RE.finditer(text):
        meta[m.group(1)] = int(m.group(2), 16)

    entries: list[ProfileEntry] = []
    for am in PROFILE_ARRAY_RE.finditer(text):
        table_name = am.group(1)
        body = am.group(2)
        body_start_line = text[: am.start(2)].count("\n") + 1
        for em in PROFILE_ENTRY_RE.finditer(body):
            rel_line = body[: em.start()].count("\n")
            entries.append(
                ProfileEntry(
                    table=table_name,
                    name=em.group(1),
                    rva=int(em.group(2), 16),
                    line=body_start_line + rel_line,
                )
            )
    return meta, entries


def parse_rva_doc(
    path: pathlib.Path,
) -> tuple[dict[str, int], list[tuple[str, int, int]], list[DocEntry], list[str]]:
    """Extract metadata, section declarations, and RVA rows from docs/rva_reference.md."""
    text = path.read_text(encoding="utf-8")
    lines = text.splitlines()

    meta: dict[str, int] = {}
    sections: list[tuple[str, int, int]] = []
    entries: list[DocEntry] = []
    errors: list[str] = []

    current_section = ""
    for line_no, line in enumerate(lines, 1):
        ts_match = DOC_TIMESTAMP_RE.search(line)
        if ts_match and "timeDateStamp" not in meta:
            meta["timeDateStamp"] = int(ts_match.group(1), 16)
        base_match = DOC_IMAGE_BASE_RE.search(line)
        if base_match and "imageBase" not in meta:
            meta["imageBase"] = int(base_match.group(1), 16)
        tot_match = DOC_TOTAL_RE.match(line)
        if tot_match:
            meta["declaredTotal"] = int(tot_match.group(1))

        sec_match = DOC_SECTION_RE.match(line)
        if sec_match:
            current_section = sec_match.group(1)
            sections.append((current_section, int(sec_match.group(2)), line_no))
            continue

        if line.startswith("| `"):
            row_match = DOC_ROW_RE.match(line)
            if not row_match:
                errors.append(f"{RVA_DOC_REL}:{line_no}: malformed table row: {line}")
                continue
            entries.append(
                DocEntry(
                    line=line_no,
                    section_title=current_section,
                    symbol=row_match.group(1),
                    rva=int(row_match.group(2), 16),
                    section=row_match.group(3),
                    note=row_match.group(4),
                )
            )

    return meta, sections, entries, errors


def check_forbidden_references(
    repo: pathlib.Path,
    rel_paths: tuple[pathlib.Path, ...],
    extra_tokens: tuple[str, ...],
) -> list[str]:
    """Fail if any scanned file contains a local filesystem path or forbidden token."""
    errors: list[str] = []
    for rel in rel_paths:
        text = (repo / rel).read_text(encoding="utf-8", errors="replace")
        for line_no, line in enumerate(text.splitlines(), 1):
            for label, pat in FORBIDDEN_PATTERNS:
                if pat.search(line):
                    errors.append(f"{rel}:{line_no}: forbidden {label} detected")
            lowered = line.lower()
            for token in extra_tokens:
                if token.lower() in lowered:
                    errors.append(f"{rel}:{line_no}: forbidden token '{token}' detected")
    return errors


def check_offline(
    repo: pathlib.Path,
    extra_forbid: tuple[str, ...],
) -> tuple[list[str], dict[str, int], list[ProfileEntry], list[DocEntry]]:
    """Run all offline checks across game_profile.cpp and docs/rva_reference.md."""
    errors: list[str] = []
    profile_path = repo / GAME_PROFILE_REL
    doc_path = repo / RVA_DOC_REL

    if not profile_path.is_file():
        return [f"missing {GAME_PROFILE_REL}"], {}, [], []
    if not doc_path.is_file():
        return [f"missing {RVA_DOC_REL}"], {}, [], []

    profile_meta, profile_entries = parse_game_profile(profile_path)
    doc_meta, doc_sections, doc_entries, parse_errors = parse_rva_doc(doc_path)
    errors.extend(parse_errors)

    if not profile_entries:
        errors.append(f"{GAME_PROFILE_REL}: no SymbolRva/PatchSite entries parsed")
    if not doc_entries:
        errors.append(f"{RVA_DOC_REL}: no RVA entries parsed")

    image_base = doc_meta.get("imageBase", DEFAULT_IMAGE_BASE)
    size_of_image = profile_meta.get("sizeOfImage", 0)

    # 1. Forbidden local paths / caller-supplied tokens
    errors.extend(
        check_forbidden_references(repo, (RVA_DOC_REL, GAME_PROFILE_REL), extra_forbid)
    )

    # 2. Metadata parity
    prof_ts = profile_meta.get("timeDateStamp")
    doc_ts = doc_meta.get("timeDateStamp")
    if prof_ts is not None and doc_ts is not None and prof_ts != doc_ts:
        errors.append(
            f"{RVA_DOC_REL}: TimeDateStamp 0x{doc_ts:08X} != "
            f"{GAME_PROFILE_REL} 0x{prof_ts:08X}"
        )

    declared_total = doc_meta.get("declaredTotal")
    if declared_total is not None and declared_total != len(doc_entries):
        errors.append(
            f"{RVA_DOC_REL}: declared total {declared_total} != parsed rows {len(doc_entries)}"
        )

    actual_by_section: dict[str, int] = {}
    for entry in doc_entries:
        actual_by_section[entry.section_title] = actual_by_section.get(entry.section_title, 0) + 1
    for title, declared_cnt, sec_line in doc_sections:
        actual_cnt = actual_by_section.get(title, 0)
        if declared_cnt != actual_cnt:
            errors.append(
                f"{RVA_DOC_REL}:{sec_line}: section '{title}' declares ({declared_cnt}) "
                f"but contains {actual_cnt} row(s)"
            )

    # 3. Profile RVA bounds & duplicates
    profile_by_name: dict[str, ProfileEntry] = {}
    profile_by_rva: dict[int, list[ProfileEntry]] = {}
    for pentry in profile_entries:
        if pentry.rva == 0 or (size_of_image and pentry.rva >= size_of_image):
            errors.append(
                f"{GAME_PROFILE_REL}:{pentry.line}: '{pentry.name}' RVA 0x{pentry.rva:X} "
                f"outside SizeOfImage 0x{size_of_image:X}"
            )
        if pentry.name in profile_by_name:
            prev = profile_by_name[pentry.name]
            errors.append(
                f"{GAME_PROFILE_REL}:{pentry.line}: duplicate symbol '{pentry.name}' "
                f"(previous at line {prev.line})"
            )
        profile_by_name[pentry.name] = pentry
        profile_by_rva.setdefault(pentry.rva, []).append(pentry)

    # 4. Doc RVA bounds, duplicate detection, base-subtracted mismatch checks
    doc_seen_symbols: dict[str, DocEntry] = {}
    doc_seen_rvas: dict[int, DocEntry] = {}

    for dentry in doc_entries:
        if dentry.rva == 0:
            errors.append(f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' has zero RVA")
        elif size_of_image and not dentry.is_struct_offset and dentry.rva >= size_of_image:
            errors.append(
                f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' RVA 0x{dentry.rva:X} "
                f"exceeds SizeOfImage 0x{size_of_image:X}"
            )

        if dentry.symbol not in PLACEHOLDER_SYMBOLS:
            if dentry.symbol in doc_seen_symbols:
                prev = doc_seen_symbols[dentry.symbol]
                errors.append(
                    f"{RVA_DOC_REL}:{dentry.line}: duplicate symbol '{dentry.symbol}' "
                    f"(0x{dentry.rva:X} vs line {prev.line} 0x{prev.rva:X})"
                )
            else:
                doc_seen_symbols[dentry.symbol] = dentry

        if not dentry.is_struct_offset:
            if dentry.rva in doc_seen_rvas:
                prev = doc_seen_rvas[dentry.rva]
                errors.append(
                    f"{RVA_DOC_REL}:{dentry.line}: duplicate RVA 0x{dentry.rva:X} "
                    f"for '{dentry.symbol}' (already '{prev.symbol}' at line {prev.line})"
                )
            else:
                doc_seen_rvas[dentry.rva] = dentry

        # Check note expression like "(0x1E5F518) + m_head (0x18)"
        expr_match = NOTE_OFFSET_EXPR_RE.search(dentry.note)
        if expr_match:
            base_val = int(expr_match.group(1), 16)
            off_val = int(expr_match.group(2), 16)
            expected = base_val + off_val
            if dentry.rva != expected:
                errors.append(
                    f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' is 0x{dentry.rva:X}, "
                    f"but note computes 0x{base_val:X} + 0x{off_val:X} = 0x{expected:X}"
                )

        if dentry.is_struct_offset:
            continue

        # Detect -ImageBase / +ImageBase shifted matches against game_profile.cpp
        if (dentry.rva + image_base) in profile_by_rva:
            matches = ", ".join(p.name for p in profile_by_rva[dentry.rva + image_base])
            errors.append(
                f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' RVA 0x{dentry.rva:X} "
                f"is shifted by -0x{image_base:X} vs {GAME_PROFILE_REL} "
                f"({matches} = 0x{dentry.rva + image_base:X})"
            )
        if dentry.rva > image_base and (dentry.rva - image_base) in profile_by_rva:
            matches = ", ".join(p.name for p in profile_by_rva[dentry.rva - image_base])
            errors.append(
                f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' RVA 0x{dentry.rva:X} "
                f"is shifted by +0x{image_base:X} vs {GAME_PROFILE_REL} "
                f"({matches} = 0x{dentry.rva - image_base:X})"
            )

        # Verify any explicit game_profile.cpp symbol named in the note matches RVA
        for prof_name, pentry in profile_by_name.items():
            if len(prof_name) >= 5 and re.search(rf"(?<![A-Za-z0-9_]){re.escape(prof_name)}(?![A-Za-z0-9_])", dentry.note):
                if dentry.rva != pentry.rva:
                    delta = pentry.rva - dentry.rva
                    errors.append(
                        f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' RVA 0x{dentry.rva:X} "
                        f"disagrees with {GAME_PROFILE_REL} '{prof_name}' = 0x{pentry.rva:X} "
                        f"(delta {delta:+#x})"
                    )

    return errors, profile_meta, profile_entries, doc_entries


def check_against_exe(
    exe_path: pathlib.Path,
    profile_meta: dict[str, int],
    profile_entries: list[ProfileEntry],
    doc_entries: list[DocEntry],
) -> list[str]:
    """Validate RVAs and declared PE sections against a real PE binary (read-only)."""
    errors: list[str] = []
    if not exe_path.is_file():
        return [f"executable not found: {exe_path}"]

    try:
        pe = parse_pe_headers(exe_path)
    except (OSError, ValueError) as exc:
        return [str(exc)]

    prof_ts = profile_meta.get("timeDateStamp")
    if prof_ts is not None and pe.time_date_stamp != prof_ts:
        errors.append(
            f"{exe_path}: TimeDateStamp 0x{pe.time_date_stamp:08X} != "
            f"expected 0x{prof_ts:08X}"
        )
    prof_img = profile_meta.get("sizeOfImage")
    if prof_img is not None and pe.size_of_image != prof_img:
        errors.append(
            f"{exe_path}: SizeOfImage 0x{pe.size_of_image:08X} != "
            f"expected 0x{prof_img:08X}"
        )

    for pentry in profile_entries:
        sec = pe.find_section(pentry.rva)
        if sec is None:
            errors.append(
                f"{GAME_PROFILE_REL}:{pentry.line}: '{pentry.name}' RVA 0x{pentry.rva:X} "
                "does not fall inside any PE section"
            )
            continue
        if pentry.table in ("kDi3GoldLuaSymbols", "kDi3GoldPatchSites") and not sec.is_executable:
            errors.append(
                f"{GAME_PROFILE_REL}:{pentry.line}: '{pentry.name}' RVA 0x{pentry.rva:X} "
                f"is in non-executable section '{sec.name}'"
            )

    for dentry in doc_entries:
        if dentry.is_struct_offset:
            continue
        sec = pe.find_section(dentry.rva)
        if sec is None:
            errors.append(
                f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' RVA 0x{dentry.rva:X} "
                "does not fall inside any PE section"
            )
            continue
        if sec.name != dentry.section:
            errors.append(
                f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' RVA 0x{dentry.rva:X} "
                f"declared in '{dentry.section}', actual PE section is '{sec.name}'"
            )
        if dentry.section == ".text" and not sec.is_executable:
            errors.append(
                f"{RVA_DOC_REL}:{dentry.line}: '{dentry.symbol}' RVA 0x{dentry.rva:X} "
                f"declared in '.text' but '{sec.name}' is not executable"
            )

    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=".", help="repository root (default: .)")
    parser.add_argument(
        "--exe",
        default=None,
        help="optional path to DisneyInfinity3.exe for read-only PE section verification",
    )
    parser.add_argument(
        "--forbid",
        action="append",
        default=[],
        help="optional extra forbidden substring to scan for (repeatable)",
    )
    args = parser.parse_args()

    repo = pathlib.Path(args.repo).resolve()
    errors, profile_meta, profile_entries, doc_entries = check_offline(
        repo, tuple(args.forbid)
    )

    if args.exe:
        errors.extend(
            check_against_exe(
                pathlib.Path(args.exe),
                profile_meta,
                profile_entries,
                doc_entries,
            )
        )

    if errors:
        for err in errors:
            print(f"ERROR: {err}", file=sys.stderr)
        print(f"verify_rvas: FAILED with {len(errors)} error(s)", file=sys.stderr)
        return 1

    mode = "offline + PE" if args.exe else "offline"
    print(
        f"verify_rvas: OK ({mode}) — "
        f"{len(profile_entries)} profile entries, {len(doc_entries)} doc entries verified"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
