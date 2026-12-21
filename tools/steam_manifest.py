#!/usr/bin/env python3
"""Parse Steam depot manifest files and verify game file integrity.

    python tools/steam_manifest.py --manifest depot.manifest --list --limit 20
    python tools/steam_manifest.py --manifest depot.manifest --game-dir <dir>
    python tools/steam_manifest.py --manifest depot.manifest --game-dir <dir> --quick --json
    python tools/steam_manifest.py --manifest depot.manifest --game-dir <dir> --include "*.dll"

Reads the binary Steam depot manifest header (<II magic 0x71F617D0 + payload
length) and decodes ContentManifestPayload.mappings entries using a minimal
pure-stdlib protobuf wire decoder (filename, size, flags, sha_content).
Skips directory entries (flags & 0x40), enforces path-traversal checks before
touching disk, and verifies file size and optional streaming SHA-1 digests.
Pure Python standard library with zero external dependencies.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import fnmatch
import hashlib
import json
import os
import pathlib
import struct
import sys
from typing import Sequence

MANIFEST_PAYLOAD_MAGIC = 0x71F617D0
DEPOT_FILE_FLAG_DIRECTORY = 0x40

DEFAULT_MAX_ERRORS = 20
MAX_PAYLOAD_BYTES = 256 * 1024 * 1024  # 256 MiB safety cap
MAX_VARINT_BYTES = 10  # 64-bit unsigned varint maximum length
SHA1_DIGEST_SIZE = 20
HASH_CHUNK_SIZE = 1024 * 1024  # 1 MiB streaming buffer

WIRE_VARINT = 0
WIRE_64BIT = 1
WIRE_LENGTH_DELIMITED = 2
WIRE_32BIT = 5


class ManifestError(Exception):
    """Raised when a manifest container, protobuf payload, or path is invalid."""


@dataclass(frozen=True)
class FileMapping:
    """Single entry decoded from ContentManifestPayload.mappings."""

    filename: str
    size: int
    flags: int = 0
    sha_content: bytes = b""

    @property
    def is_directory(self) -> bool:
        return bool(self.flags & DEPOT_FILE_FLAG_DIRECTORY)

    @property
    def sha1_hex(self) -> str:
        return self.sha_content.hex()


@dataclass
class VerificationReport:
    """Aggregated result of verifying a game directory against a manifest."""

    manifest: str
    game_dir: str
    quick: bool
    total_entries: int = 0
    skipped_directories: int = 0
    skipped_filtered: int = 0
    checked: int = 0
    ok: int = 0
    missing: int = 0
    mismatched: int = 0
    extra: list[str] = field(default_factory=list)
    extra_count: int = 0
    errors: list[dict[str, object]] = field(default_factory=list)
    errors_truncated: int = 0

    @property
    def passed(self) -> bool:
        return self.missing == 0 and self.mismatched == 0

    def to_dict(self) -> dict[str, object]:
        return {
            "manifest": self.manifest,
            "game_dir": self.game_dir,
            "quick": self.quick,
            "ok": self.ok,
            "missing": self.missing,
            "mismatched": self.mismatched,
            "extra": self.extra,
            "extra_count": self.extra_count,
            "checked": self.checked,
            "skipped_directories": self.skipped_directories,
            "skipped_filtered": self.skipped_filtered,
            "total_entries": self.total_entries,
            "errors": self.errors,
            "errors_truncated": self.errors_truncated,
            "passed": self.passed,
        }


def _decode_varint(buf: memoryview, pos: int, end: int) -> tuple[int, int]:
    """Decode an unsigned base-128 protobuf varint within buf[pos:end]."""
    value = 0
    shift = 0
    for count in range(MAX_VARINT_BYTES):
        if pos >= end:
            raise ManifestError("truncated protobuf varint")
        byte = buf[pos]
        pos += 1
        if count == MAX_VARINT_BYTES - 1 and byte > 0x01:
            raise ManifestError("protobuf varint overflows uint64")
        value |= (byte & 0x7F) << shift
        if not (byte & 0x80):
            return value, pos
        shift += 7
    raise ManifestError("protobuf varint exceeds maximum length")


def _read_length_delimited(buf: memoryview, pos: int, end: int) -> tuple[memoryview, int]:
    """Read a length-delimited protobuf field slice within buf[pos:end]."""
    length, pos = _decode_varint(buf, pos, end)
    field_end = pos + length
    if field_end > end:
        raise ManifestError(
            f"truncated length-delimited protobuf field (need {length} bytes, have {end - pos})"
        )
    return buf[pos:field_end], field_end


def _skip_field(buf: memoryview, pos: int, end: int, wire_type: int) -> int:
    """Advance past an unknown protobuf field according to its wire type."""
    if wire_type == WIRE_VARINT:
        _, pos = _decode_varint(buf, pos, end)
        return pos
    if wire_type == WIRE_64BIT:
        if pos + 8 > end:
            raise ManifestError("truncated 64-bit protobuf field")
        return pos + 8
    if wire_type == WIRE_LENGTH_DELIMITED:
        _, pos = _read_length_delimited(buf, pos, end)
        return pos
    if wire_type == WIRE_32BIT:
        if pos + 4 > end:
            raise ManifestError("truncated 32-bit protobuf field")
        return pos + 4
    raise ManifestError(f"unsupported protobuf wire type {wire_type}")


def _parse_file_mapping(buf: memoryview) -> FileMapping:
    """Decode one FileMapping submessage."""
    pos = 0
    end = len(buf)
    filename = ""
    size = 0
    flags = 0
    sha_content = b""

    while pos < end:
        tag, pos = _decode_varint(buf, pos, end)
        field_number = tag >> 3
        wire_type = tag & 0x07
        if field_number == 0:
            raise ManifestError("invalid protobuf field number 0 in FileMapping")

        if field_number == 1:
            if wire_type != WIRE_LENGTH_DELIMITED:
                raise ManifestError(f"unexpected wire type {wire_type} for FileMapping.filename")
            raw, pos = _read_length_delimited(buf, pos, end)
            try:
                filename = bytes(raw).decode("utf-8", errors="strict")
            except UnicodeDecodeError as exc:
                raise ManifestError(f"invalid UTF-8 in FileMapping.filename: {exc}") from exc
        elif field_number == 2:
            if wire_type != WIRE_VARINT:
                raise ManifestError(f"unexpected wire type {wire_type} for FileMapping.size")
            size, pos = _decode_varint(buf, pos, end)
        elif field_number == 3:
            if wire_type != WIRE_VARINT:
                raise ManifestError(f"unexpected wire type {wire_type} for FileMapping.flags")
            flags, pos = _decode_varint(buf, pos, end)
        elif field_number == 5:
            if wire_type != WIRE_LENGTH_DELIMITED:
                raise ManifestError(
                    f"unexpected wire type {wire_type} for FileMapping.sha_content"
                )
            raw, pos = _read_length_delimited(buf, pos, end)
            sha_content = bytes(raw)
            if sha_content and len(sha_content) != SHA1_DIGEST_SIZE:
                raise ManifestError(
                    f"invalid sha_content length {len(sha_content)} for '{filename}' "
                    f"(expected {SHA1_DIGEST_SIZE})"
                )
        else:
            pos = _skip_field(buf, pos, end, wire_type)

    if not filename:
        raise ManifestError("FileMapping entry is missing filename")

    return FileMapping(filename=filename, size=size, flags=flags, sha_content=sha_content)


def _validate_header(header: bytes, max_payload_bytes: int) -> int:
    """Validate the 8-byte manifest header and return the payload length."""
    if len(header) < 8:
        raise ManifestError(
            f"truncated manifest header (expected 8 bytes, got {len(header)})"
        )
    magic, payload_length = struct.unpack_from("<II", header, 0)
    if magic != MANIFEST_PAYLOAD_MAGIC:
        raise ManifestError(
            f"bad manifest magic 0x{magic:08X} (expected 0x{MANIFEST_PAYLOAD_MAGIC:08X})"
        )
    if payload_length > max_payload_bytes:
        raise ManifestError(
            f"oversized manifest payload {payload_length} bytes "
            f"(maximum {max_payload_bytes} bytes)"
        )
    return payload_length


def _parse_payload(payload: memoryview) -> list[FileMapping]:
    """Decode ContentManifestPayload.mappings entries from serialized bytes."""
    mappings: list[FileMapping] = []
    pos = 0
    end = len(payload)

    while pos < end:
        tag, pos = _decode_varint(payload, pos, end)
        field_number = tag >> 3
        wire_type = tag & 0x07
        if field_number == 0:
            raise ManifestError("invalid protobuf field number 0 in ContentManifestPayload")

        if field_number == 1:
            if wire_type != WIRE_LENGTH_DELIMITED:
                raise ManifestError(
                    f"unexpected wire type {wire_type} for ContentManifestPayload.mappings"
                )
            raw_mapping, pos = _read_length_delimited(payload, pos, end)
            mappings.append(_parse_file_mapping(raw_mapping))
        else:
            pos = _skip_field(payload, pos, end, wire_type)

    return mappings


def parse_manifest_bytes(
    data: bytes,
    max_payload_bytes: int = MAX_PAYLOAD_BYTES,
) -> list[FileMapping]:
    """Parse a binary Steam depot manifest from an in-memory bytes buffer."""
    payload_length = _validate_header(data[:8], max_payload_bytes)
    available = len(data) - 8
    if payload_length > available:
        raise ManifestError(
            f"truncated manifest payload (header declares {payload_length} bytes, "
            f"only {available} available)"
        )
    return _parse_payload(memoryview(data)[8 : 8 + payload_length])


def parse_manifest_file(
    manifest_path: pathlib.Path,
    max_payload_bytes: int = MAX_PAYLOAD_BYTES,
) -> list[FileMapping]:
    """Parse a binary Steam depot manifest from disk without over-reading."""
    try:
        with manifest_path.open("rb") as stream:
            header = stream.read(8)
            payload_length = _validate_header(header, max_payload_bytes)
            payload = stream.read(payload_length)
    except OSError as exc:
        raise ManifestError(f"failed to read manifest '{manifest_path}': {exc}") from exc

    if len(payload) != payload_length:
        raise ManifestError(
            f"truncated manifest payload in '{manifest_path}' "
            f"(header declares {payload_length} bytes, got {len(payload)})"
        )
    return _parse_payload(memoryview(payload))


def normalize_manifest_path(raw_path: str) -> str:
    """Normalize a manifest entry path to POSIX form and reject traversal."""
    if "\x00" in raw_path:
        raise ManifestError(f"manifest path contains NUL byte: {raw_path!r}")
    normalized = raw_path.replace("\\", "/")
    if normalized.startswith("/") or (
        len(normalized) >= 2 and normalized[0].isalpha() and normalized[1] == ":"
    ):
        raise ManifestError(f"manifest path must be relative: '{raw_path}'")

    parts: list[str] = []
    for segment in normalized.split("/"):
        if segment in ("", "."):
            continue
        if segment == "..":
            raise ManifestError(f"manifest path escapes game directory: '{raw_path}'")
        parts.append(segment)

    if not parts:
        raise ManifestError(f"manifest path is empty after normalization: '{raw_path}'")
    return "/".join(parts)


def _matches_filters(
    rel_path: str,
    includes: Sequence[str],
    excludes: Sequence[str],
) -> bool:
    if includes:
        if not any(fnmatch.fnmatch(rel_path, pat.replace("\\", "/")) for pat in includes):
            return False
    if excludes:
        if any(fnmatch.fnmatch(rel_path, pat.replace("\\", "/")) for pat in excludes):
            return False
    return True


def _is_within_root(candidate: pathlib.Path, root_norm: str) -> bool:
    cand_norm = os.path.normcase(os.path.realpath(os.fspath(candidate)))
    try:
        return os.path.commonpath([cand_norm, root_norm]) == root_norm
    except ValueError:
        return False


def _sha1_file(path: pathlib.Path) -> bytes:
    digest = hashlib.sha1()
    with path.open("rb") as stream:
        while True:
            chunk = stream.read(HASH_CHUNK_SIZE)
            if not chunk:
                break
            digest.update(chunk)
    return digest.digest()


def _record_error(
    report: VerificationReport,
    max_errors: int,
    entry: dict[str, object],
) -> None:
    if len(report.errors) < max_errors:
        report.errors.append(entry)
    else:
        report.errors_truncated += 1


def verify_manifest(
    manifest_path: pathlib.Path,
    game_dir: pathlib.Path,
    *,
    includes: Sequence[str] = (),
    excludes: Sequence[str] = (),
    quick: bool = False,
    check_extra: bool = False,
    max_errors: int = DEFAULT_MAX_ERRORS,
    mappings: Sequence[FileMapping] | None = None,
) -> VerificationReport:
    """Verify files in game_dir against parsed manifest mappings."""
    if max_errors < 0:
        raise ManifestError("--max-errors must be non-negative")
    if not game_dir.is_dir():
        raise ManifestError(f"game directory does not exist or is not a directory: '{game_dir}'")

    entries = list(mappings) if mappings is not None else parse_manifest_file(manifest_path)
    report = VerificationReport(
        manifest=str(manifest_path),
        game_dir=str(game_dir),
        quick=quick,
        total_entries=len(entries),
    )
    root_norm = os.path.normcase(os.path.realpath(os.fspath(game_dir)))
    expected_paths: set[str] = set()

    for mapping in entries:
        if mapping.is_directory:
            report.skipped_directories += 1
            continue

        rel_path = normalize_manifest_path(mapping.filename)
        if not _matches_filters(rel_path, includes, excludes):
            report.skipped_filtered += 1
            continue

        expected_paths.add(os.path.normcase(rel_path))
        report.checked += 1
        target = game_dir.joinpath(*rel_path.split("/"))

        if not _is_within_root(target, root_norm):
            raise ManifestError(f"resolved path escapes game directory: '{rel_path}'")

        if not os.path.lexists(target):
            report.missing += 1
            _record_error(
                report,
                max_errors,
                {"path": rel_path, "reason": "missing", "expected_size": mapping.size},
            )
            continue

        if not target.is_file():
            report.mismatched += 1
            _record_error(
                report,
                max_errors,
                {"path": rel_path, "reason": "not_a_file", "expected_size": mapping.size},
            )
            continue

        try:
            actual_size = target.stat().st_size
        except OSError as exc:
            report.mismatched += 1
            _record_error(
                report,
                max_errors,
                {"path": rel_path, "reason": "stat_error", "detail": str(exc)},
            )
            continue

        if actual_size != mapping.size:
            report.mismatched += 1
            _record_error(
                report,
                max_errors,
                {
                    "path": rel_path,
                    "reason": "size_mismatch",
                    "expected_size": mapping.size,
                    "actual_size": actual_size,
                },
            )
            continue

        if not quick and mapping.sha_content:
            try:
                actual_sha = _sha1_file(target)
            except OSError as exc:
                report.mismatched += 1
                _record_error(
                    report,
                    max_errors,
                    {"path": rel_path, "reason": "read_error", "detail": str(exc)},
                )
                continue
            if actual_sha != mapping.sha_content:
                report.mismatched += 1
                _record_error(
                    report,
                    max_errors,
                    {
                        "path": rel_path,
                        "reason": "sha1_mismatch",
                        "expected_sha1": mapping.sha1_hex,
                        "actual_sha1": actual_sha.hex(),
                    },
                )
                continue

        report.ok += 1

    if check_extra:
        extras: list[str] = []
        for dirpath, _dirnames, filenames in os.walk(game_dir):
            base = pathlib.Path(dirpath)
            for name in filenames:
                rel = (base / name).relative_to(game_dir).as_posix()
                if not _matches_filters(rel, includes, excludes):
                    continue
                if os.path.normcase(rel) not in expected_paths:
                    extras.append(rel)
        extras.sort()
        report.extra_count = len(extras)
        report.extra = extras[:max_errors] if max_errors >= 0 else extras

    return report


def _format_list_output(
    manifest_path: pathlib.Path,
    mappings: Sequence[FileMapping],
    *,
    includes: Sequence[str],
    excludes: Sequence[str],
    limit: int | None,
    as_json: bool,
) -> str:
    filtered = [
        m
        for m in mappings
        if _matches_filters(normalize_manifest_path(m.filename), includes, excludes)
    ]
    dir_count = sum(1 for m in filtered if m.is_directory)
    file_count = len(filtered) - dir_count
    shown_entries = filtered[:limit] if limit is not None else filtered

    if as_json:
        payload = {
            "manifest": str(manifest_path),
            "total_entries": len(mappings),
            "matched_entries": len(filtered),
            "files": file_count,
            "directories": dir_count,
            "shown": len(shown_entries),
            "entries": [
                {
                    "filename": m.filename,
                    "size": m.size,
                    "flags": m.flags,
                    "is_directory": m.is_directory,
                    "sha1": m.sha1_hex,
                }
                for m in shown_entries
            ],
        }
        return json.dumps(payload, indent=2)

    lines = [
        f"manifest: {manifest_path}",
        f"entries={len(mappings)} matched={len(filtered)} files={file_count} dirs={dir_count}",
    ]
    for entry in shown_entries:
        kind = "DIR " if entry.is_directory else "FILE"
        sha = entry.sha1_hex if entry.sha_content else "-"
        lines.append(f"  {kind} {entry.size:>12}  {sha}  {entry.filename}")
    if limit is not None and len(filtered) > len(shown_entries):
        lines.append(f"  ... ({len(filtered) - len(shown_entries)} more entries)")
    return "\n".join(lines)


def _format_verify_text(report: VerificationReport) -> str:
    lines = [
        f"manifest: {report.manifest}",
        f"game_dir: {report.game_dir}",
        (
            f"ok={report.ok} missing={report.missing} mismatched={report.mismatched} "
            f"extra={report.extra_count} checked={report.checked} "
            f"skipped_dirs={report.skipped_directories} "
            f"skipped_filtered={report.skipped_filtered}"
        ),
    ]
    for err in report.errors:
        reason = err.get("reason", "error")
        path = err.get("path", "")
        if reason == "size_mismatch":
            lines.append(
                f"  MISMATCH {path}: size {err.get('actual_size')} != "
                f"expected {err.get('expected_size')}"
            )
        elif reason == "sha1_mismatch":
            lines.append(
                f"  MISMATCH {path}: sha1 {err.get('actual_sha1')} != "
                f"expected {err.get('expected_sha1')}"
            )
        elif reason == "missing":
            lines.append(f"  MISSING  {path} (expected {err.get('expected_size')} bytes)")
        else:
            detail = err.get("detail")
            suffix = f" ({detail})" if detail else ""
            lines.append(f"  ERROR    {path}: {reason}{suffix}")
    if report.errors_truncated:
        lines.append(f"  ... ({report.errors_truncated} additional errors suppressed)")
    for rel in report.extra:
        lines.append(f"  EXTRA    {rel}")
    if report.extra_count > len(report.extra):
        lines.append(f"  ... ({report.extra_count - len(report.extra)} additional extra files)")
    lines.append("result: PASS" if report.passed else "result: FAIL")
    return "\n".join(lines)


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Parse Steam depot manifest protobuf files and verify game files."
    )
    parser.add_argument(
        "--manifest",
        required=True,
        type=pathlib.Path,
        help="path to binary Steam .manifest file",
    )
    parser.add_argument(
        "--game-dir",
        type=pathlib.Path,
        help="game installation directory to verify (required unless --list is used)",
    )
    parser.add_argument(
        "--list",
        action="store_true",
        help="list manifest entry count and entries instead of verifying files",
    )
    parser.add_argument(
        "--limit",
        type=int,
        default=None,
        help="maximum number of entries to print when --list is specified",
    )
    parser.add_argument(
        "--include",
        action="append",
        default=[],
        metavar="GLOB",
        help="only include manifest paths matching this glob (repeatable)",
    )
    parser.add_argument(
        "--exclude",
        action="append",
        default=[],
        metavar="GLOB",
        help="exclude manifest paths matching this glob (repeatable)",
    )
    parser.add_argument(
        "--quick",
        action="store_true",
        help="verify file sizes only and skip SHA-1 content hashing",
    )
    parser.add_argument(
        "--check-extra",
        action="store_true",
        help="also report files present in --game-dir that are absent from the manifest",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="emit machine-readable JSON output",
    )
    parser.add_argument(
        "--max-errors",
        type=int,
        default=DEFAULT_MAX_ERRORS,
        metavar="N",
        help=f"maximum number of error/extra entries reported (default: {DEFAULT_MAX_ERRORS})",
    )
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    if args.max_errors < 0:
        print("steam_manifest: --max-errors must be non-negative", file=sys.stderr)
        return 2
    if args.limit is not None and args.limit < 0:
        print("steam_manifest: --limit must be non-negative", file=sys.stderr)
        return 2
    if not args.list and args.game_dir is None:
        print("steam_manifest: --game-dir is required unless --list is used", file=sys.stderr)
        return 2

    try:
        mappings = parse_manifest_file(args.manifest)
        if args.list:
            print(
                _format_list_output(
                    args.manifest,
                    mappings,
                    includes=args.include,
                    excludes=args.exclude,
                    limit=args.limit,
                    as_json=args.json,
                )
            )
            return 0

        report = verify_manifest(
            args.manifest,
            args.game_dir,
            includes=args.include,
            excludes=args.exclude,
            quick=args.quick,
            check_extra=args.check_extra,
            max_errors=args.max_errors,
            mappings=mappings,
        )
    except ManifestError as exc:
        print(f"steam_manifest: {exc}", file=sys.stderr)
        return 2

    if args.json:
        print(json.dumps(report.to_dict(), indent=2))
    else:
        print(_format_verify_text(report))

    return 0 if report.passed else 1


if __name__ == "__main__":
    sys.exit(main())
