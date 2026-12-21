#!/usr/bin/env python3
"""Validate binary Disney Infinity 3.0 mod assets.

    python tools/asset_validator.py <path>
    python tools/asset_validator.py <path> --scaleform --strict
    python tools/asset_validator.py <path> --scaleform --fix-scaleform-srgb
    python tools/asset_validator.py <path> --json

Supported extensions:
    .dct    String dictionary hash table ("DICT" magic, PC version 0x2000)
    .tbody  Texture payload (raw DDS, 16-byte prefixed DDS, or TEXB container)
    .mtb    Material/texture bundle container sanity check
    .sx     Compiled script bytecode header/size sanity check
    .dds    DirectDraw Surface header and optional Scaleform linear check

Exit codes:
    0  All checked files are clean (or warnings only without --strict).
    1  One or more errors were found, or the target path does not exist.
    2  Warnings were found with --strict enabled (and no errors).

Pure Python standard library with zero external dependencies.
"""

from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass, field
import json
import pathlib
import struct
import sys
from typing import Sequence

SUPPORTED_EXTENSIONS = (".dct", ".tbody", ".mtb", ".sx", ".dds")

# Dictionary (.dct) binary constants.
DCT_MAGIC = 0x54434944       # b"DICT" little-endian
DCT_MAGIC_BE = 0x44494354    # b"TCID" byte-swapped indicator
DCT_VERSION_PC = 0x2000
DCT_VERSION_CONSOLE = 0x3000
DCT_HEADER_SIZE = 16
DCT_ENTRY_SIZE = 8

# Material/texture bundle (.mtb) and texture payload (.tbody) constants.
MTB_MAGIC = b"MTB\x00"
MTB_MIN_SIZE = 16
MTB_MIN_HEADER_SIZE = 52
MTB_SECTION_TAGS = (b"MATP", b"TEXB", b"SSET")

TBODY_MIN_SIZE = 16
TBODY_TEXB_MAGIC = b"TEXB"
TBODY_DDS_PREFIX_OFFSET = 16

# Compiled script (.sx) constants.
SX_MIN_SIZE = 16
SX_KNOWN_MAGICS = (b"SLNG", b"SX\x00\x00", b"\x1bLua", b"SCRP")

# Microsoft DirectDraw Surface (DDS) constants.
DDS_MAGIC = b"DDS "
DDS_HEADER_DWORD_SIZE = 124
DDS_HEADER_TOTAL_SIZE = 4 + DDS_HEADER_DWORD_SIZE  # 128 bytes
DDS_PF_SIZE = 32
DDS_CAPS3_OFFSET = 116
DDS_CAPS3_SRGB_BIT = 0x1
DDS_DX10_FOURCC = b"DX10"
DDS_DX10_HEADER_SIZE = 20

# DXGI_FORMAT *_SRGB values (DirectX dxgiformat.h specification).
DXGI_SRGB_FORMATS: dict[int, str] = {
    29: "DXGI_FORMAT_R8G8B8A8_UNORM_SRGB",
    72: "DXGI_FORMAT_BC1_UNORM_SRGB",
    75: "DXGI_FORMAT_BC2_UNORM_SRGB",
    78: "DXGI_FORMAT_BC3_UNORM_SRGB",
    91: "DXGI_FORMAT_B8G8R8A8_UNORM_SRGB",
    93: "DXGI_FORMAT_B8G8R8X8_UNORM_SRGB",
    99: "DXGI_FORMAT_BC7_UNORM_SRGB",
}


@dataclass
class Finding:
    """Single validation diagnostic attached to an asset file."""

    severity: str  # "error" | "warning" | "info"
    code: str
    message: str
    offset: int | None = None


@dataclass
class FileResult:
    """Validation outcome for one asset file."""

    path: str
    asset_type: str
    size: int
    findings: list[Finding] = field(default_factory=list)
    fixed: bool = False

    @property
    def error_count(self) -> int:
        return sum(1 for item in self.findings if item.severity == "error")

    @property
    def warning_count(self) -> int:
        return sum(1 for item in self.findings if item.severity == "warning")

    def to_dict(self) -> dict[str, object]:
        return {
            "path": self.path,
            "asset_type": self.asset_type,
            "size": self.size,
            "fixed": self.fixed,
            "errors": self.error_count,
            "warnings": self.warning_count,
            "findings": [asdict(item) for item in self.findings],
        }


def validate_dct_bytes(data: bytes) -> list[Finding]:
    """Validate a binary .dct dictionary buffer."""
    findings: list[Finding] = []
    size = len(data)
    if size == 0:
        findings.append(Finding("error", "EMPTY_FILE", "dictionary file is empty"))
        return findings

    if size < DCT_HEADER_SIZE:
        findings.append(
            Finding(
                "error",
                "DCT_TRUNCATED_HEADER",
                f"file is {size} bytes, shorter than the {DCT_HEADER_SIZE}-byte DICT header",
                offset=0,
            )
        )
        return findings

    magic, version, entry_count, _meta = struct.unpack_from("<IIII", data, 0)
    if magic == DCT_MAGIC_BE:
        findings.append(
            Finding(
                "error",
                "DCT_BIG_ENDIAN",
                "byte-swapped DICT magic (big-endian console format is not supported on PC)",
                offset=0,
            )
        )
        return findings

    if magic != DCT_MAGIC:
        findings.append(
            Finding(
                "error",
                "DCT_BAD_MAGIC",
                f"expected DICT magic 0x{DCT_MAGIC:08X}, found 0x{magic:08X}",
                offset=0,
            )
        )
        return findings

    if version == DCT_VERSION_CONSOLE:
        findings.append(
            Finding(
                "error",
                "DCT_CONSOLE_VERSION",
                f"unsupported console dictionary version 0x{version:X}; expected PC 0x{DCT_VERSION_PC:X}",
                offset=4,
            )
        )
    elif version != DCT_VERSION_PC:
        findings.append(
            Finding(
                "error",
                "DCT_UNKNOWN_VERSION",
                f"unexpected dictionary version 0x{version:X}; expected PC 0x{DCT_VERSION_PC:X}",
                offset=4,
            )
        )

    if entry_count == 0:
        findings.append(
            Finding("error", "DCT_EMPTY_TABLE", "dictionary hash table declares 0 entries", offset=8)
        )
        return findings

    table_end = DCT_HEADER_SIZE + entry_count * DCT_ENTRY_SIZE
    if table_end > size:
        findings.append(
            Finding(
                "error",
                "DCT_TABLE_TRUNCATED",
                f"table requires {table_end} bytes ({entry_count} slots), file is {size} bytes",
                offset=8,
            )
        )
        return findings

    empty_slots = 0
    oob_count = 0
    first_oob_offset: int | None = None
    unterminated_count = 0

    for idx in range(entry_count):
        slot_offset = DCT_HEADER_SIZE + idx * DCT_ENTRY_SIZE
        key_hash, str_offset = struct.unpack_from("<II", data, slot_offset)
        if key_hash == 0 and str_offset == 0:
            empty_slots += 1
            continue

        if str_offset >= size:
            oob_count += 1
            if first_oob_offset is None:
                first_oob_offset = slot_offset
        elif data.find(b"\x00", str_offset) == -1:
            unterminated_count += 1

    if empty_slots == 0:
        findings.append(
            Finding(
                "error",
                "DCT_TABLE_FULL",
                "hash table has no empty (0, 0) terminator slot; linear probing cannot terminate",
                offset=DCT_HEADER_SIZE,
            )
        )

    if oob_count > 0:
        findings.append(
            Finding(
                "error",
                "DCT_STRING_OFFSET_OOB",
                f"{oob_count} table slot(s) point past end of file ({size} bytes)",
                offset=first_oob_offset,
            )
        )

    if unterminated_count > 0:
        findings.append(
            Finding(
                "warning",
                "DCT_UNTERMINATED_STRING",
                f"{unterminated_count} table slot(s) reference strings without a NUL terminator",
            )
        )

    return findings


def validate_dds_buffer(
    data: bytes,
    base_offset: int = 0,
    scaleform: bool = False,
    fix_scaleform_srgb: bool = False,
) -> tuple[list[Finding], bytes | None]:
    """Validate a DDS header starting at ``base_offset``.

    Returns ``(findings, patched_bytes_or_none)``. ``patched_bytes_or_none`` is
    only populated when ``fix_scaleform_srgb`` clears the ``dwCaps3`` sRGB bit.
    """
    findings: list[Finding] = []
    size = len(data)
    remaining = size - base_offset

    if remaining <= 0:
        findings.append(Finding("error", "EMPTY_FILE", "DDS payload is empty", offset=base_offset))
        return findings, None

    if remaining < DDS_HEADER_TOTAL_SIZE:
        findings.append(
            Finding(
                "error",
                "DDS_TRUNCATED_HEADER",
                f"DDS header requires {DDS_HEADER_TOTAL_SIZE} bytes, found {remaining}",
                offset=base_offset,
            )
        )
        return findings, None

    magic = data[base_offset:base_offset + 4]
    if magic != DDS_MAGIC:
        findings.append(
            Finding(
                "error",
                "DDS_BAD_MAGIC",
                f"expected DDS magic b'DDS ', found {magic!r}",
                offset=base_offset,
            )
        )
        return findings, None

    dw_size, _dw_flags, height, width = struct.unpack_from("<IIII", data, base_offset + 4)
    if dw_size != DDS_HEADER_DWORD_SIZE:
        findings.append(
            Finding(
                "error",
                "DDS_BAD_HEADER_SIZE",
                f"expected DDS header dwSize={DDS_HEADER_DWORD_SIZE}, found {dw_size}",
                offset=base_offset + 4,
            )
        )

    if width == 0 or height == 0:
        findings.append(
            Finding(
                "error",
                "DDS_ZERO_DIMENSION",
                f"invalid DDS dimensions {width}x{height}",
                offset=base_offset + 12,
            )
        )

    pf_size = struct.unpack_from("<I", data, base_offset + 76)[0]
    if pf_size != DDS_PF_SIZE:
        findings.append(
            Finding(
                "error",
                "DDS_BAD_PIXELFORMAT_SIZE",
                f"expected DDS pixel format dwSize={DDS_PF_SIZE}, found {pf_size}",
                offset=base_offset + 76,
            )
        )

    fourcc = data[base_offset + 84:base_offset + 88]
    caps3_pos = base_offset + DDS_CAPS3_OFFSET
    dw_caps3 = struct.unpack_from("<I", data, caps3_pos)[0]
    patched: bytearray | None = None
    check_scaleform = scaleform or fix_scaleform_srgb

    if check_scaleform:
        if dw_caps3 & DDS_CAPS3_SRGB_BIT:
            if fix_scaleform_srgb:
                new_caps3 = dw_caps3 & ~DDS_CAPS3_SRGB_BIT
                patched = bytearray(data)
                struct.pack_into("<I", patched, caps3_pos, new_caps3)
                findings.append(
                    Finding(
                        "info",
                        "DDS_SCALEFORM_SRGB_FIXED",
                        f"cleared dwCaps3 sRGB bit (0x{dw_caps3:X} -> 0x{new_caps3:X})",
                        offset=caps3_pos,
                    )
                )
                if new_caps3 != 0:
                    findings.append(
                        Finding(
                            "warning",
                            "DDS_SCALEFORM_CAPS3_NONZERO",
                            f"dwCaps3 still has non-zero bits (0x{new_caps3:X}) after clearing sRGB bit",
                            offset=caps3_pos,
                        )
                    )
            else:
                findings.append(
                    Finding(
                        "warning",
                        "DDS_SCALEFORM_SRGB_CAPS3",
                        f"dwCaps3 has sRGB bit set (0x{dw_caps3:X}); Scaleform UI textures require linear flags",
                        offset=caps3_pos,
                    )
                )
        elif dw_caps3 != 0:
            findings.append(
                Finding(
                    "warning",
                    "DDS_SCALEFORM_CAPS3_NONZERO",
                    f"dwCaps3 is non-zero (0x{dw_caps3:X}); Scaleform UI textures expect dwCaps3 == 0",
                    offset=caps3_pos,
                )
            )

    if fourcc == DDS_DX10_FOURCC:
        dx10_offset = base_offset + DDS_HEADER_TOTAL_SIZE
        if size < dx10_offset + DDS_DX10_HEADER_SIZE:
            findings.append(
                Finding(
                    "error",
                    "DDS_TRUNCATED_DX10_HEADER",
                    f"DX10 extended header requires {DDS_DX10_HEADER_SIZE} bytes at offset {dx10_offset}",
                    offset=dx10_offset,
                )
            )
        elif check_scaleform:
            dxgi_format = struct.unpack_from("<I", data, dx10_offset)[0]
            fmt_name = DXGI_SRGB_FORMATS.get(dxgi_format)
            if fmt_name is not None:
                findings.append(
                    Finding(
                        "warning",
                        "DDS_SCALEFORM_SRGB_DXGI",
                        f"DXGI format {dxgi_format} ({fmt_name}) is sRGB; Scaleform UI textures expect linear formats",
                        offset=dx10_offset,
                    )
                )

    return findings, bytes(patched) if patched is not None else None


def validate_tbody_bytes(
    data: bytes,
    scaleform: bool = False,
    fix_scaleform_srgb: bool = False,
) -> tuple[list[Finding], bytes | None]:
    """Validate a .tbody texture payload buffer."""
    size = len(data)
    if size == 0:
        return [Finding("error", "EMPTY_FILE", "texture payload file is empty")], None

    if size < TBODY_MIN_SIZE:
        return [
            Finding(
                "error",
                "TBODY_TRUNCATED",
                f"file is {size} bytes, shorter than the {TBODY_MIN_SIZE}-byte minimum header",
                offset=0,
            )
        ], None

    if data[:4] == DDS_MAGIC:
        return validate_dds_buffer(data, base_offset=0, scaleform=scaleform, fix_scaleform_srgb=fix_scaleform_srgb)

    if size >= TBODY_DDS_PREFIX_OFFSET + 4 and data[TBODY_DDS_PREFIX_OFFSET:TBODY_DDS_PREFIX_OFFSET + 4] == DDS_MAGIC:
        return validate_dds_buffer(
            data,
            base_offset=TBODY_DDS_PREFIX_OFFSET,
            scaleform=scaleform,
            fix_scaleform_srgb=fix_scaleform_srgb,
        )

    if data[:4] == TBODY_TEXB_MAGIC:
        return [], None

    if not any(data):
        return [Finding("error", "TBODY_ALL_ZERO", "texture payload file contains only zero bytes")], None

    return [
        Finding(
            "warning",
            "TBODY_UNRECOGNIZED_HEADER",
            f"unrecognized .tbody header magic {data[:4]!r} (expected DDS or TEXB container)",
            offset=0,
        )
    ], None


def validate_mtb_bytes(data: bytes) -> list[Finding]:
    """Validate a .mtb material/texture bundle buffer."""
    size = len(data)
    if size == 0:
        return [Finding("error", "EMPTY_FILE", "material bundle file is empty")]

    if size < MTB_MIN_SIZE:
        return [
            Finding(
                "error",
                "MTB_TRUNCATED",
                f"file is {size} bytes, shorter than the {MTB_MIN_SIZE}-byte minimum container size",
                offset=0,
            )
        ]

    if not any(data):
        return [Finding("error", "MTB_ALL_ZERO", "material bundle file contains only zero bytes")]

    findings: list[Finding] = []
    if data[:4] == MTB_MAGIC:
        if size < MTB_MIN_HEADER_SIZE:
            findings.append(
                Finding(
                    "error",
                    "MTB_TRUNCATED_HEADER",
                    f"MTB header requires at least {MTB_MIN_HEADER_SIZE} bytes, found {size}",
                    offset=0,
                )
            )
            return findings
        version = struct.unpack_from("<I", data, 4)[0]
        if version == 0:
            findings.append(
                Finding("warning", "MTB_ZERO_VERSION", "MTB header version is 0", offset=4)
            )
        return findings

    if any(tag in data[:16] for tag in MTB_SECTION_TAGS):
        return findings

    findings.append(
        Finding(
            "warning",
            "MTB_UNKNOWN_MAGIC",
            f"unrecognized .mtb header prefix {data[:4]!r}",
            offset=0,
        )
    )
    return findings


def validate_sx_bytes(data: bytes) -> list[Finding]:
    """Validate a compiled .sx script bytecode buffer."""
    size = len(data)
    if size == 0:
        return [Finding("error", "EMPTY_FILE", "compiled script file is empty")]

    if size < SX_MIN_SIZE:
        return [
            Finding(
                "error",
                "SX_TRUNCATED",
                f"file is {size} bytes, shorter than the {SX_MIN_SIZE}-byte minimum script header",
                offset=0,
            )
        ]

    if not any(data):
        return [Finding("error", "SX_ALL_ZERO", "compiled script file contains only zero bytes")]

    if any(data.startswith(magic) for magic in SX_KNOWN_MAGICS):
        return []

    return [
        Finding(
            "warning",
            "SX_UNKNOWN_MAGIC",
            f"unrecognized script bytecode magic {data[:4]!r}",
            offset=0,
        )
    ]


def validate_file(
    path: pathlib.Path,
    scaleform: bool = False,
    fix_scaleform_srgb: bool = False,
) -> FileResult:
    """Read and validate a single supported asset file."""
    suffix = path.suffix.lower()
    data = path.read_bytes()
    patched: bytes | None = None

    if suffix == ".dct":
        findings = validate_dct_bytes(data)
    elif suffix == ".tbody":
        findings, patched = validate_tbody_bytes(
            data,
            scaleform=scaleform,
            fix_scaleform_srgb=fix_scaleform_srgb,
        )
    elif suffix == ".mtb":
        findings = validate_mtb_bytes(data)
    elif suffix == ".sx":
        findings = validate_sx_bytes(data)
    elif suffix == ".dds":
        findings, patched = validate_dds_buffer(
            data,
            base_offset=0,
            scaleform=scaleform,
            fix_scaleform_srgb=fix_scaleform_srgb,
        )
    else:
        findings = [
            Finding("error", "UNSUPPORTED_EXTENSION", f"unsupported asset extension {suffix or '<none>'}")
        ]

    fixed = False
    if patched is not None:
        path.write_bytes(patched)
        fixed = True

    return FileResult(
        path=path.as_posix(),
        asset_type=suffix.lstrip(".") or "unknown",
        size=len(patched) if patched is not None else len(data),
        findings=findings,
        fixed=fixed,
    )


def collect_targets(root: pathlib.Path) -> list[pathlib.Path]:
    """Return supported asset files for a file path or directory tree."""
    if root.is_file():
        return [root]
    files = [
        item
        for item in root.rglob("*")
        if item.is_file() and item.suffix.lower() in SUPPORTED_EXTENSIONS
    ]
    return sorted(files, key=lambda p: p.as_posix().lower())


def build_report(results: Sequence[FileResult]) -> dict[str, object]:
    """Assemble a JSON-serializable summary report."""
    total_errors = sum(item.error_count for item in results)
    total_warnings = sum(item.warning_count for item in results)
    total_fixed = sum(1 for item in results if item.fixed)
    return {
        "files_checked": len(results),
        "errors": total_errors,
        "warnings": total_warnings,
        "fixed": total_fixed,
        "results": [item.to_dict() for item in results],
    }


def format_text_report(results: Sequence[FileResult]) -> str:
    """Format validation results as concise human-readable lines."""
    lines: list[str] = []
    for result in results:
        for finding in result.findings:
            loc = f"@{finding.offset}" if finding.offset is not None else ""
            lines.append(
                f"[{finding.severity.upper()}] {result.path}{loc}: {finding.code} - {finding.message}"
            )
    total_errors = sum(item.error_count for item in results)
    total_warnings = sum(item.warning_count for item in results)
    total_fixed = sum(1 for item in results if item.fixed)
    summary = (
        f"asset_validator: {len(results)} file(s) checked, "
        f"{total_errors} error(s), {total_warnings} warning(s)"
    )
    if total_fixed:
        summary += f", {total_fixed} fixed"
    lines.append(summary)
    return "\n".join(lines)


def parse_args(argv: Sequence[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("path", help="Asset file or directory to validate")
    parser.add_argument("--json", action="store_true", help="Emit validation report as JSON")
    parser.add_argument(
        "--scaleform",
        action="store_true",
        help="Check DDS/tbody textures for Scaleform-incompatible sRGB flags and formats",
    )
    parser.add_argument(
        "--fix-scaleform-srgb",
        action="store_true",
        help="Safely clear dwCaps3 sRGB bit (offset 116) on flagged DDS/tbody textures",
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Exit with code 2 when warnings are present without errors",
    )
    return parser.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv)
    target = pathlib.Path(args.path)
    if not target.exists():
        print(f"asset_validator: path not found: {target}", file=sys.stderr)
        return 1

    files = collect_targets(target)
    results = [
        validate_file(
            item,
            scaleform=args.scaleform,
            fix_scaleform_srgb=args.fix_scaleform_srgb,
        )
        for item in files
    ]

    if args.json:
        print(json.dumps(build_report(results), indent=2))
    else:
        print(format_text_report(results))

    total_errors = sum(item.error_count for item in results)
    total_warnings = sum(item.warning_count for item in results)
    if total_errors > 0:
        return 1
    if args.strict and total_warnings > 0:
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
