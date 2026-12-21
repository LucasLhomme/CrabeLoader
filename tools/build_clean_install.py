#!/usr/bin/env python3
"""Create an isolated vanilla game install using NTFS hard links.

    python tools/build_clean_install.py --src <vanilla_dir> --dest <clean_dir>
    python tools/build_clean_install.py --src <vanilla_dir> --dest <clean_dir> --mod-zip mod.zip
    python tools/build_clean_install.py --src <vanilla_dir> --dest <clean_dir> --dry-run

Uses os.link to hard-link files without duplicating disk space and falls back
to shutil.copy2 when linking across volumes or unsupported filesystems.
Writes steam_appid.txt (default 541670) and optionally overlays a mod archive
after validating every member against path traversal (zip-slip) and breaking
any existing hard links so the source directory is never modified.
Pure Python standard library with zero external dependencies.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import errno
import os
import pathlib
import shutil
import sys
import zipfile

DEFAULT_STEAM_APPID = "541670"
MAX_LISTED_OVERLAYS = 20

# Errno values indicating hard links are unsupported across the source/dest pair.
_HARDLINK_FALLBACK_ERRNOS = frozenset(
    code
    for code in (
        getattr(errno, "EXDEV", None),
        getattr(errno, "EPERM", None),
        getattr(errno, "EACCES", None),
        getattr(errno, "ENOTSUP", None),
        getattr(errno, "EOPNOTSUPP", None),
        getattr(errno, "ENOSYS", None),
        getattr(errno, "EMLINK", None),
    )
    if code is not None
)

# Windows ERROR_NOT_SAME_DEVICE (17), ERROR_ACCESS_DENIED (5), ERROR_INVALID_FUNCTION (1).
_HARDLINK_FALLBACK_WINERRORS = frozenset((1, 5, 17, 50, 1142))

_SYMLINK_MODE = 0o120000
_FILETYPE_MASK = 0o170000


class BuildError(Exception):
    """Raised when inputs or archive entries fail validation."""


@dataclass
class InstallSummary:
    """Counts and metadata produced by a clean-install run."""

    src: pathlib.Path
    dest: pathlib.Path
    steam_appid: str
    dry_run: bool = False
    linked: int = 0
    copied: int = 0
    skipped: int = 0
    overlaid: list[str] = field(default_factory=list)


def _norm(path: pathlib.Path | str) -> str:
    return os.path.normcase(os.path.realpath(os.fspath(path)))


def is_same_or_within(candidate: pathlib.Path, parent: pathlib.Path) -> bool:
    """Return True if candidate resolves to parent or any path inside parent."""
    cand_norm = _norm(candidate)
    parent_norm = _norm(parent)
    try:
        return os.path.commonpath([cand_norm, parent_norm]) == parent_norm
    except ValueError:
        # Different Windows drives cannot contain one another.
        return False


def is_strictly_within(candidate: pathlib.Path, parent: pathlib.Path) -> bool:
    """Return True if candidate resolves to a strict descendant of parent."""
    cand_norm = _norm(candidate)
    parent_norm = _norm(parent)
    if cand_norm == parent_norm:
        return False
    try:
        return os.path.commonpath([cand_norm, parent_norm]) == parent_norm
    except ValueError:
        return False


def _nearest_existing_ancestor(path: pathlib.Path) -> pathlib.Path:
    cur = path
    while not cur.exists() and cur != cur.parent:
        cur = cur.parent
    return cur


def _same_device(src: pathlib.Path, dest: pathlib.Path) -> bool:
    try:
        src_dev = os.stat(src).st_dev
        dst_dev = os.stat(_nearest_existing_ancestor(dest)).st_dev
        return src_dev == dst_dev
    except OSError:
        return False


def _is_hardlink_fallback_error(exc: OSError) -> bool:
    if exc.errno in _HARDLINK_FALLBACK_ERRNOS:
        return True
    winerr = getattr(exc, "winerror", None)
    return winerr in _HARDLINK_FALLBACK_WINERRORS


def _is_cross_device_error(exc: OSError) -> bool:
    return exc.errno == getattr(errno, "EXDEV", None) or getattr(exc, "winerror", None) == 17


def _is_zip_symlink(info: zipfile.ZipInfo) -> bool:
    return ((info.external_attr >> 16) & _FILETYPE_MASK) == _SYMLINK_MODE


def _validate_steam_appid(appid: str) -> str:
    cleaned = appid.strip()
    if not cleaned or not cleaned.isdigit() or int(cleaned) <= 0:
        raise BuildError(f"invalid --steam-appid value: {appid!r} (expected positive integer)")
    return cleaned


def _validate_zip_member_path(raw_name: str, dest_root: pathlib.Path) -> tuple[pathlib.PurePosixPath, pathlib.Path]:
    """Validate a single zip member name and return (relative_posix, resolved_target)."""
    if "\x00" in raw_name:
        raise BuildError(f"zip entry contains null byte: {raw_name!r}")

    normalized = raw_name.replace("\\", "/")
    if normalized.startswith("/"):
        raise BuildError(f"zip entry uses absolute path: {raw_name!r}")

    # Reject Windows drive-letter paths (e.g. C:foo or C:/foo) on every platform.
    if len(normalized) >= 2 and normalized[0].isalpha() and normalized[1] == ":":
        raise BuildError(f"zip entry uses drive-qualified path: {raw_name!r}")

    pure = pathlib.PurePosixPath(normalized)
    if any(part == ".." for part in pure.parts):
        raise BuildError(f"zip entry escapes destination (zip-slip): {raw_name!r}")

    clean_parts = [part for part in pure.parts if part not in ("", ".")]
    if not clean_parts:
        return pathlib.PurePosixPath("."), dest_root

    rel_posix = pathlib.PurePosixPath(*clean_parts)
    target = dest_root.joinpath(*clean_parts)
    if not is_strictly_within(target, dest_root):
        raise BuildError(f"zip entry escapes destination (zip-slip): {raw_name!r}")

    return rel_posix, target


def collect_zip_overlay(zip_path: pathlib.Path, dest_root: pathlib.Path) -> list[tuple[zipfile.ZipInfo, str, pathlib.Path]]:
    """Validate every member of zip_path before extracting anything."""
    if not zip_path.exists():
        raise BuildError(f"mod zip does not exist: {zip_path}")
    if not zip_path.is_file():
        raise BuildError(f"mod zip is not a file: {zip_path}")

    entries: list[tuple[zipfile.ZipInfo, str, pathlib.Path]] = []
    try:
        with zipfile.ZipFile(zip_path, "r") as zf:
            for info in zf.infolist():
                if _is_zip_symlink(info):
                    raise BuildError(f"zip entry is a symlink (disallowed): {info.filename!r}")
                rel_posix, target = _validate_zip_member_path(info.filename, dest_root)
                if info.is_dir() or info.filename.replace("\\", "/").endswith("/"):
                    continue
                if rel_posix.as_posix() == ".":
                    raise BuildError(f"invalid zip file entry: {info.filename!r}")
                entries.append((info, rel_posix.as_posix(), target))
    except zipfile.BadZipFile as exc:
        raise BuildError(f"invalid mod zip {zip_path}: {exc}") from exc

    return entries


def _remove_existing_file_or_link(target: pathlib.Path) -> None:
    """Break any existing file or hard link at target without modifying linked targets."""
    if target.is_symlink() or target.is_file():
        target.unlink()
    elif target.exists():
        raise BuildError(f"destination path is a directory where a file is expected: {target}")


def _link_or_copy(
    src_file: pathlib.Path,
    dst_file: pathlib.Path,
    force_copy: bool,
) -> tuple[bool, bool]:
    """Place src_file at dst_file. Returns (used_copy, hit_cross_device)."""
    if dst_file.exists() or dst_file.is_symlink():
        _remove_existing_file_or_link(dst_file)

    if not force_copy:
        try:
            os.link(src_file, dst_file)
            return False, False
        except OSError as exc:
            if not _is_hardlink_fallback_error(exc):
                raise
            cross_device = _is_cross_device_error(exc)
            shutil.copy2(src_file, dst_file)
            return True, cross_device

    shutil.copy2(src_file, dst_file)
    return True, force_copy


def _write_steam_appid(dest: pathlib.Path, appid: str) -> None:
    target = dest / "steam_appid.txt"
    if target.exists() or target.is_symlink():
        _remove_existing_file_or_link(target)
    target.write_text(f"{appid}\n", encoding="ascii")


def _extract_overlay(
    zip_path: pathlib.Path,
    validated_entries: list[tuple[zipfile.ZipInfo, str, pathlib.Path]],
) -> None:
    with zipfile.ZipFile(zip_path, "r") as zf:
        for info, _rel_name, target in validated_entries:
            target.parent.mkdir(parents=True, exist_ok=True)
            # Always unlink before opening so a hard link to --src is never overwritten.
            if target.exists() or target.is_symlink():
                _remove_existing_file_or_link(target)
            with zf.open(info, "r") as src_stream, open(target, "wb") as dst_stream:
                shutil.copyfileobj(src_stream, dst_stream)


def build_clean_install(
    src: pathlib.Path,
    dest: pathlib.Path,
    *,
    mod_zip: pathlib.Path | None = None,
    steam_appid: str = DEFAULT_STEAM_APPID,
    force: bool = False,
    dry_run: bool = False,
) -> InstallSummary:
    """Validate arguments and build (or dry-run) the isolated clean install."""
    appid = _validate_steam_appid(steam_appid)

    src_resolved = src.resolve()
    if not src_resolved.exists():
        raise BuildError(f"source directory does not exist: {src}")
    if not src_resolved.is_dir():
        raise BuildError(f"source path is not a directory: {src}")

    dest_resolved = dest.resolve()
    if is_same_or_within(dest_resolved, src_resolved):
        raise BuildError(f"destination cannot equal or be inside source: dest={dest}, src={src}")

    if dest_resolved.exists():
        if not dest_resolved.is_dir():
            raise BuildError(f"destination exists and is not a directory: {dest}")
        if any(dest_resolved.iterdir()) and not force:
            raise BuildError(
                f"destination directory is not empty: {dest} (pass --force to overwrite colliding files)"
            )

    overlay_entries: list[tuple[zipfile.ZipInfo, str, pathlib.Path]] = []
    if mod_zip is not None:
        overlay_entries = collect_zip_overlay(mod_zip.resolve(), dest_resolved)

    summary = InstallSummary(
        src=src_resolved,
        dest=dest_resolved,
        steam_appid=appid,
        dry_run=dry_run,
    )

    if not dry_run:
        dest_resolved.mkdir(parents=True, exist_ok=True)

    force_copy = dry_run and not _same_device(src_resolved, dest_resolved)

    for root, dirnames, filenames in os.walk(src_resolved, followlinks=False):
        root_path = pathlib.Path(root)
        rel_root = root_path.relative_to(src_resolved)

        # Keep traversal deterministic and skip symlinked directories.
        dirnames[:] = sorted(d for d in dirnames if not (root_path / d).is_symlink())

        dst_dir = dest_resolved / rel_root
        if not dry_run:
            dst_dir.mkdir(parents=True, exist_ok=True)

        for filename in sorted(filenames):
            src_file = root_path / filename
            if rel_root == pathlib.Path(".") and filename.lower() == "steam_appid.txt":
                summary.skipped += 1
                continue

            if src_file.is_symlink():
                summary.skipped += 1
                continue

            dst_file = dst_dir / filename
            if dry_run:
                if force_copy:
                    summary.copied += 1
                else:
                    summary.linked += 1
            else:
                used_copy, hit_exdev = _link_or_copy(src_file, dst_file, force_copy)
                if hit_exdev:
                    force_copy = True
                if used_copy:
                    summary.copied += 1
                else:
                    summary.linked += 1

    if not dry_run:
        _write_steam_appid(dest_resolved, appid)

    if overlay_entries:
        if not dry_run:
            _extract_overlay(mod_zip.resolve(), overlay_entries)
        summary.overlaid = [rel_name for _info, rel_name, _target in overlay_entries]

    return summary


def format_summary(summary: InstallSummary) -> str:
    """Format a concise summary report for stdout."""
    prefix = "[dry-run] " if summary.dry_run else ""
    lines = [
        f"{prefix}Clean install ready: {summary.dest}",
        f"  source: {summary.src}",
        (
            f"  files: linked={summary.linked}, copied={summary.copied}, "
            f"overlaid={len(summary.overlaid)}, skipped={summary.skipped}"
        ),
        f"  steam_appid.txt: {summary.steam_appid}",
    ]
    if summary.overlaid:
        shown = summary.overlaid[:MAX_LISTED_OVERLAYS]
        lines.append("  overlaid files:")
        for rel_name in shown:
            lines.append(f"    - {rel_name}")
        remaining = len(summary.overlaid) - len(shown)
        if remaining > 0:
            lines.append(f"    ... and {remaining} more")
    return "\n".join(lines)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Build an isolated vanilla test install using NTFS hard links (with copy fallback)."
    )
    parser.add_argument("--src", required=True, type=pathlib.Path, help="Vanilla game install directory")
    parser.add_argument("--dest", required=True, type=pathlib.Path, help="Target clean install directory")
    parser.add_argument(
        "--mod-zip",
        type=pathlib.Path,
        default=None,
        help="Optional mod archive (.zip) to safely overlay onto the destination",
    )
    parser.add_argument(
        "--steam-appid",
        default=DEFAULT_STEAM_APPID,
        help=f"App ID written to steam_appid.txt (default: {DEFAULT_STEAM_APPID})",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="Allow writing into a non-empty destination directory (overwrites colliding files)",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Validate inputs and print planned operations without modifying the filesystem",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        summary = build_clean_install(
            args.src,
            args.dest,
            mod_zip=args.mod_zip,
            steam_appid=args.steam_appid,
            force=args.force,
            dry_run=args.dry_run,
        )
    except BuildError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    except OSError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    print(format_summary(summary))
    return 0


if __name__ == "__main__":
    sys.exit(main())
