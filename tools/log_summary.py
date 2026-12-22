#!/usr/bin/env python3
"""Summarize the latest CrabeLoader session from loader.log.

    python tools/log_summary.py                         # ./loader.log
    python tools/log_summary.py path/to/loader.log
    python tools/log_summary.py --grep "VfsHook|ERROR"
    python tools/log_summary.py --max-lines 40 --diagnostics diagnostics.jsonl

Reads backwards from the end of loader.log in fixed-size binary chunks so
multi-tens-of-megabytes logs are summarized without loading earlier sessions.
Lines are grouped by level and message (ignoring timestamps) with [xN] counts,
highlighting errors, warnings, and key loader lifecycle events.
Pure Python standard library with zero external dependencies.
"""

from __future__ import annotations

import argparse
from collections import Counter
from dataclasses import dataclass
import json
import pathlib
import re
import sys

DEFAULT_LOG_PATH = "loader.log"
DEFAULT_MAX_LINES = 60
DEFAULT_CHUNK_SIZE = 1024 * 1024  # 1 MiB
DEFAULT_MAX_SCAN_MB = 64

# Emitted by initLogger() in src/main.cpp when CrabeLoader opens loader.log.
SESSION_START_RE = re.compile(r"\bCrabeLoader v\S+ initialized\b")

# Emitted by Logger::writeLog() in src/shared/logger.cpp.
LOG_LINE_RE = re.compile(
    r"^\[(?P<timestamp>\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3})\] "
    r"\[(?P<level>[A-Z]+)\] (?P<message>.*)$"
)

# High-signal loader lifecycle lines emitted by src/main.cpp and src/application/.
LIFECYCLE_RE = re.compile(
    r"(?:"
    r"CrabeLoader v\S+ initialized|"
    r"CrabeLoader: crash reports|"
    r"CrabeLoader started\.|"
    r"CrabeLoader DLL (?:loaded|unloaded)\.|"
    r"Loader: initialized|"
    r"Loader: game Lua state|"
    r"Loader: injecting |"
    r"Loader: Lua state (?:INJECTED|UNINJECTED)|"
    r"PluginApi: .+ started with plugin API|"
    r"VfsOverrideManager|"
    r"VfsHook"
    r")"
)


@dataclass
class DeduplicatedLine:
    """Aggregated occurrences of a single normalized log message."""

    level: str
    message: str
    category: str
    count: int = 1
    first_ts: str | None = None
    last_ts: str | None = None

    def format_line(self) -> str:
        prefix = f"[{self.level}] " if self.level != "RAW" else ""
        suffix = f" [x{self.count}]" if self.count > 1 else ""
        return f"{prefix}{self.message}{suffix}"


@dataclass
class SessionReadResult:
    """Lines extracted from the tail of a log file."""

    lines: list[str]
    found_marker: bool
    truncated: bool
    file_size: int
    bytes_scanned: int


@dataclass
class DiagnosticsSummary:
    """Compact summary of an optional JSONL diagnostics file."""

    exists: bool
    records: int = 0
    malformed: int = 0
    non_object: int = 0
    error_count: int = 0
    warning_count: int = 0
    first_ts: str | None = None
    last_ts: str | None = None
    events: Counter[str] | None = None
    error_samples: Counter[str] | None = None
    truncated: bool = False


def read_latest_session_lines(
    path: pathlib.Path,
    chunk_size: int = DEFAULT_CHUNK_SIZE,
    max_scan_bytes: int = DEFAULT_MAX_SCAN_MB * 1024 * 1024,
) -> SessionReadResult:
    """Read backwards from the end of ``path`` until the latest session marker."""
    if chunk_size <= 0:
        raise ValueError("chunk_size must be positive")

    file_size = path.stat().st_size
    if file_size == 0:
        return SessionReadResult([], False, False, 0, 0)

    pos = file_size
    bytes_scanned = 0
    carry = b""
    reversed_lines: list[str] = []
    found_marker = False
    truncated = False

    with path.open("rb") as fh:
        while pos > 0:
            if max_scan_bytes > 0 and bytes_scanned >= max_scan_bytes:
                truncated = True
                break
            read_len = min(chunk_size, pos)
            if max_scan_bytes > 0:
                read_len = min(read_len, max_scan_bytes - bytes_scanned)
            pos -= read_len
            fh.seek(pos)
            chunk = fh.read(read_len)
            bytes_scanned += len(chunk)

            data = chunk + carry
            parts = data.split(b"\n")
            if pos > 0:
                carry = parts[0]
                complete = parts[1:]
            else:
                carry = b""
                complete = parts

            for raw in reversed(complete):
                line = raw.rstrip(b"\r").decode("utf-8", errors="replace")
                if not line and not reversed_lines:
                    continue
                reversed_lines.append(line)
                if SESSION_START_RE.search(line):
                    found_marker = True
                    break
            if found_marker:
                break

    if not found_marker and carry:
        leftover = carry.rstrip(b"\r").decode("utf-8", errors="replace")
        if leftover:
            reversed_lines.append(leftover)

    reversed_lines.reverse()
    return SessionReadResult(
        lines=reversed_lines,
        found_marker=found_marker,
        truncated=truncated,
        file_size=file_size,
        bytes_scanned=bytes_scanned,
    )


def classify_line(level: str, message: str) -> str:
    """Categorize a parsed log line for prioritized summary output."""
    if level in ("ERROR", "ERR", "FATAL", "CRITICAL") or message.startswith("CRASH:"):
        return "error"
    if level in ("WARNING", "WARN"):
        return "warning"
    if LIFECYCLE_RE.search(message):
        return "lifecycle"
    return "other"


def parse_and_deduplicate(lines: list[str]) -> tuple[list[DeduplicatedLine], str | None, str | None]:
    """Parse CrabeLoader log lines and merge duplicates preserving first-seen order."""
    entries: list[DeduplicatedLine] = []
    index_by_key: dict[tuple[str, str], int] = {}
    first_ts: str | None = None
    last_ts: str | None = None

    for raw in lines:
        match = LOG_LINE_RE.match(raw)
        if match:
            timestamp = match.group("timestamp")
            level = match.group("level")
            message = match.group("message")
            if first_ts is None:
                first_ts = timestamp
            last_ts = timestamp
        else:
            level = "RAW"
            message = raw

        key = (level, message)
        existing_idx = index_by_key.get(key)
        if existing_idx is not None:
            item = entries[existing_idx]
            item.count += 1
            if match:
                item.last_ts = timestamp
        else:
            category = classify_line(level, message)
            ts = timestamp if match else None
            index_by_key[key] = len(entries)
            entries.append(
                DeduplicatedLine(
                    level=level,
                    message=message,
                    category=category,
                    count=1,
                    first_ts=ts,
                    last_ts=ts,
                )
            )

    return entries, first_ts, last_ts


def _extract_string(obj: dict[str, object], keys: tuple[str, ...]) -> str | None:
    for key in keys:
        value = obj.get(key)
        if isinstance(value, str) and value:
            return value
    return None


def summarize_diagnostics_jsonl(
    path: pathlib.Path,
    chunk_size: int = DEFAULT_CHUNK_SIZE,
    max_scan_bytes: int = DEFAULT_MAX_SCAN_MB * 1024 * 1024,
) -> DiagnosticsSummary:
    """Summarize an optional diagnostics JSONL file from its tail."""
    if not path.is_file():
        return DiagnosticsSummary(exists=False)

    file_size = path.stat().st_size
    if file_size == 0:
        return DiagnosticsSummary(
            exists=True,
            events=Counter(),
            error_samples=Counter(),
        )

    read_start = 0
    truncated = False
    if max_scan_bytes > 0 and file_size > max_scan_bytes:
        read_start = file_size - max_scan_bytes
        truncated = True

    events: Counter[str] = Counter()
    error_samples: Counter[str] = Counter()
    records = 0
    malformed = 0
    non_object = 0
    error_count = 0
    warning_count = 0
    first_ts: str | None = None
    last_ts: str | None = None

    with path.open("rb") as fh:
        fh.seek(read_start)
        if read_start > 0:
            # Drop the partial first line when seeking into the middle of the file.
            fh.readline()
        while True:
            raw = fh.readline(chunk_size)
            if not raw:
                break
            text = raw.decode("utf-8", errors="replace").strip()
            if not text:
                continue
            try:
                parsed = json.loads(text)
            except json.JSONDecodeError:
                malformed += 1
                continue
            if not isinstance(parsed, dict):
                non_object += 1
                continue

            records += 1
            ts = _extract_string(parsed, ("timestamp", "ts", "time"))
            if ts is not None:
                if first_ts is None:
                    first_ts = ts
                last_ts = ts

            event_name = _extract_string(parsed, ("event", "kind", "type"))
            if event_name is not None:
                events[event_name] += 1

            level = _extract_string(parsed, ("level", "severity"))
            level_upper = level.upper() if level is not None else ""
            if level_upper in ("ERROR", "ERR", "FATAL", "CRITICAL"):
                error_count += 1
                msg = _extract_string(parsed, ("message", "msg", "error"))
                sample = f"{event_name}: {msg}" if (event_name and msg) else (msg or event_name)
                if sample:
                    error_samples[sample] += 1
            elif level_upper in ("WARNING", "WARN"):
                warning_count += 1

    return DiagnosticsSummary(
        exists=True,
        records=records,
        malformed=malformed,
        non_object=non_object,
        error_count=error_count,
        warning_count=warning_count,
        first_ts=first_ts,
        last_ts=last_ts,
        events=events,
        error_samples=error_samples,
        truncated=truncated,
    )


def _format_diagnostics_section(path: pathlib.Path, diag: DiagnosticsSummary) -> list[str]:
    if not diag.exists:
        return [f"Diagnostics ({path.name}): file not found"]

    parts = [
        f"{diag.records} record(s)",
        f"{diag.malformed} invalid",
        f"errors={diag.error_count}",
        f"warnings={diag.warning_count}",
    ]
    if diag.non_object:
        parts.append(f"non_object={diag.non_object}")
    if diag.truncated:
        parts.append("tail-truncated")
    if diag.first_ts and diag.last_ts:
        parts.append(f"{diag.first_ts} -> {diag.last_ts}")

    out = [f"Diagnostics ({path.name}): " + ", ".join(parts)]
    if diag.events:
        top_events = ", ".join(
            f"{name} [x{count}]" if count > 1 else name
            for name, count in diag.events.most_common(6)
        )
        out.append(f"  events: {top_events}")
    if diag.error_samples:
        for sample, count in diag.error_samples.most_common(5):
            suffix = f" [x{count}]" if count > 1 else ""
            out.append(f"  error: {sample}{suffix}")
    return out


def _cap_lines(lines: list[str], max_lines: int) -> list[str]:
    """Enforce a hard line cap, appending an omission counter when truncated."""
    if max_lines <= 0:
        return []
    if len(lines) <= max_lines:
        return lines
    if max_lines == 1:
        return [f"... ({len(lines)} line(s) truncated)"]
    omitted = len(lines) - (max_lines - 1)
    return lines[: max_lines - 1] + [f"... ({omitted} more line(s) omitted)"]


def build_summary_lines(
    log_path: pathlib.Path,
    result: SessionReadResult,
    grep_pattern: re.Pattern[str] | None = None,
    max_lines: int = DEFAULT_MAX_LINES,
    diagnostics_path: pathlib.Path | None = None,
    diagnostics: DiagnosticsSummary | None = None,
) -> list[str]:
    """Render the complete capped summary for a session."""
    source_lines = result.lines
    if grep_pattern is not None:
        filtered_lines = [line for line in source_lines if grep_pattern.search(line)]
    else:
        filtered_lines = source_lines

    entries, first_ts, last_ts = parse_and_deduplicate(filtered_lines)
    errors = [e for e in entries if e.category == "error"]
    warnings = [e for e in entries if e.category == "warning"]
    lifecycle = [e for e in entries if e.category == "lifecycle"]
    others = [e for e in entries if e.category == "other"]

    err_total = sum(e.count for e in errors)
    warn_total = sum(e.count for e in warnings)

    notes: list[str] = []
    if not result.found_marker:
        notes.append("no session marker found")
    if result.truncated:
        notes.append("tail scan limit reached")
    notes_str = f" ({', '.join(notes)})" if notes else ""

    output: list[str] = []
    window = f"{first_ts} -> {last_ts}" if (first_ts and last_ts) else "no timestamps"
    output.append(
        f"Log summary: {log_path.name} | {window} | "
        f"{len(source_lines)} line(s) scanned ({result.bytes_scanned} B / {result.file_size} B){notes_str}"
    )

    if grep_pattern is not None:
        output.append(
            f"Filter /{grep_pattern.pattern}/: {len(filtered_lines)} matched, "
            f"{len(entries)} unique | errors={err_total}, warnings={warn_total}"
        )
        for entry in entries:
            output.append(f"  {entry.format_line()}")
    else:
        output.append(
            f"Counts: {len(entries)} unique | errors={err_total} ({len(errors)} unique), "
            f"warnings={warn_total} ({len(warnings)} unique), lifecycle={len(lifecycle)}"
        )

        if errors:
            output.append("Errors:")
            for entry in errors:
                output.append(f"  {entry.format_line()}")

        if warnings:
            output.append("Warnings:")
            for entry in warnings:
                output.append(f"  {entry.format_line()}")

        if lifecycle:
            output.append("Lifecycle:")
            for entry in lifecycle:
                output.append(f"  {entry.format_line()}")

    if diagnostics_path is not None and diagnostics is not None:
        output.extend(_format_diagnostics_section(diagnostics_path, diagnostics))

    if grep_pattern is None and others and len(output) < max_lines:
        # Fill remaining budget with non-highlighted lines so quiet logs stay informative.
        remaining = max_lines - len(output)
        if remaining >= 2:
            output.append("Other:")
            for entry in others:
                output.append(f"  {entry.format_line()}")

    return _cap_lines(output, max_lines)


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Summarize the latest CrabeLoader session in loader.log."
    )
    parser.add_argument(
        "log_path",
        nargs="?",
        default=DEFAULT_LOG_PATH,
        help=f"Path to loader.log (default: {DEFAULT_LOG_PATH}).",
    )
    parser.add_argument(
        "--grep",
        default=None,
        help="Optional regex filter applied to lines in the latest session.",
    )
    parser.add_argument(
        "-i",
        "--ignore-case",
        action="store_true",
        help="Match --grep pattern case-insensitively.",
    )
    parser.add_argument(
        "--max-lines",
        type=int,
        default=DEFAULT_MAX_LINES,
        help=f"Maximum number of output lines (default: {DEFAULT_MAX_LINES}).",
    )
    parser.add_argument(
        "--diagnostics",
        default=None,
        help="Optional path to a JSONL diagnostics file to summarize.",
    )
    parser.add_argument(
        "--max-scan-mb",
        type=int,
        default=DEFAULT_MAX_SCAN_MB,
        help=(
            f"Maximum megabytes to scan backwards from the file tail "
            f"(default: {DEFAULT_MAX_SCAN_MB}, 0 = unlimited)."
        ),
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)

    if args.max_lines < 1:
        print("log_summary: --max-lines must be at least 1", file=sys.stderr)
        return 2
    if args.max_scan_mb < 0:
        print("log_summary: --max-scan-mb must be >= 0", file=sys.stderr)
        return 2

    grep_pattern: re.Pattern[str] | None = None
    if args.grep is not None:
        flags = re.IGNORECASE if args.ignore_case else 0
        try:
            grep_pattern = re.compile(args.grep, flags)
        except re.error as exc:
            print(f"log_summary: invalid --grep regex: {exc}", file=sys.stderr)
            return 2

    log_path = pathlib.Path(args.log_path)
    if not log_path.is_file():
        print(f"log_summary: log file not found: {log_path}", file=sys.stderr)
        return 2

    max_scan_bytes = args.max_scan_mb * 1024 * 1024
    result = read_latest_session_lines(log_path, max_scan_bytes=max_scan_bytes)

    diagnostics_path: pathlib.Path | None = None
    diagnostics: DiagnosticsSummary | None = None
    if args.diagnostics is not None:
        diagnostics_path = pathlib.Path(args.diagnostics)
        diagnostics = summarize_diagnostics_jsonl(
            diagnostics_path, max_scan_bytes=max_scan_bytes
        )

    summary_lines = build_summary_lines(
        log_path=log_path,
        result=result,
        grep_pattern=grep_pattern,
        max_lines=args.max_lines,
        diagnostics_path=diagnostics_path,
        diagnostics=diagnostics,
    )
    for line in summary_lines:
        print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
