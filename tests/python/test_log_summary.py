#!/usr/bin/env python3
"""Unit tests for tools/log_summary.py using unittest and temporary files."""

from __future__ import annotations

import contextlib
import io
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import log_summary  # noqa: E402


def _run_cli(args: list[str]) -> tuple[int, str, str]:
    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
        code = log_summary.main(args)
    return code, stdout_buf.getvalue(), stderr_buf.getvalue()


class LogSummaryTests(unittest.TestCase):
    def test_multi_session_isolation_keeps_only_latest(self) -> None:
        content = "\n".join(
            [
                "[2026-01-01 10:00:00.001] [INFO] CrabeLoader v1.0.0 initialized (built old, commit aaa, loaded as CrabeLoader.asi).",
                "[2026-01-01 10:00:01.000] [ERROR] OLD_SESSION_ERROR_MUST_NOT_APPEAR",
                "[2026-01-01 10:00:02.000] [WARNING] OLD_SESSION_WARNING_MUST_NOT_APPEAR",
                "[2026-01-01 11:00:00.001] [INFO] CrabeLoader v1.2.0 initialized (built new, commit bbb, loaded as CrabeLoader.asi).",
                "[2026-01-01 11:00:00.500] [INFO] Loader: initialized against profile 'di3_gold'.",
                "[2026-01-01 11:00:01.000] [WARNING] NEW_SESSION_WARNING",
                "[2026-01-01 11:00:02.000] [ERROR] NEW_SESSION_ERROR",
                "",
            ]
        )
        with tempfile.TemporaryDirectory() as tmp:
            log_path = pathlib.Path(tmp) / "loader.log"
            log_path.write_text(content, encoding="utf-8")

            code, out, err = _run_cli([str(log_path)])
            self.assertEqual(code, 0, err)
            self.assertNotIn("OLD_SESSION_ERROR_MUST_NOT_APPEAR", out)
            self.assertNotIn("OLD_SESSION_WARNING_MUST_NOT_APPEAR", out)
            self.assertIn("CrabeLoader v1.2.0 initialized", out)
            self.assertIn("NEW_SESSION_WARNING", out)
            self.assertIn("NEW_SESSION_ERROR", out)
            self.assertIn("errors=1", out)
            self.assertIn("warnings=1", out)

    def test_deduplication_counts_and_crash_prefix(self) -> None:
        content = "\n".join(
            [
                "[2026-01-01 12:00:00.000] [INFO] CrabeLoader v1.2.0 initialized (built now, commit ccc, loaded as CrabeLoader.asi).",
                "[2026-01-01 12:00:01.000] [WARNING] repeated warning",
                "[2026-01-01 12:00:02.000] [WARNING] repeated warning",
                "[2026-01-01 12:00:03.000] [WARNING] repeated warning",
                "[2026-01-01 12:00:04.000] [ERROR] disk read failed",
                "[2026-01-01 12:00:05.000] [ERROR] disk read failed",
                "[2026-01-01 12:00:06.000] [INFO] CRASH: access violation recorded",
                "",
            ]
        )
        with tempfile.TemporaryDirectory() as tmp:
            log_path = pathlib.Path(tmp) / "loader.log"
            log_path.write_text(content, encoding="utf-8")

            code, out, err = _run_cli([str(log_path)])
            self.assertEqual(code, 0, err)
            self.assertIn("[WARNING] repeated warning [x3]", out)
            self.assertIn("[ERROR] disk read failed [x2]", out)
            self.assertIn("CRASH: access violation recorded", out)
            self.assertIn("errors=3 (2 unique)", out)
            self.assertIn("warnings=3 (1 unique)", out)

    def test_grep_filtering_and_invalid_regex(self) -> None:
        content = "\n".join(
            [
                "[2026-01-01 12:00:00.000] [INFO] CrabeLoader v1.2.0 initialized (built now, commit ccc, loaded as CrabeLoader.asi).",
                "[2026-01-01 12:00:01.000] [DEBUG] VfsHook: redirected foo",
                "[2026-01-01 12:00:02.000] [DEBUG] VfsHook: redirected foo",
                "[2026-01-01 12:00:03.000] [INFO] unrelated message",
                "",
            ]
        )
        with tempfile.TemporaryDirectory() as tmp:
            log_path = pathlib.Path(tmp) / "loader.log"
            log_path.write_text(content, encoding="utf-8")

            code, out, err = _run_cli([str(log_path), "--grep", "vfshook", "-i"])
            self.assertEqual(code, 0, err)
            self.assertIn("2 matched, 1 unique", out)
            self.assertIn("[DEBUG] VfsHook: redirected foo [x2]", out)
            self.assertNotIn("unrelated message", out)

            bad_code, _, bad_err = _run_cli([str(log_path), "--grep", "[unclosed"])
            self.assertEqual(bad_code, 2)
            self.assertIn("invalid --grep regex", bad_err)

    def test_max_lines_cap_is_strict(self) -> None:
        lines = [
            "[2026-01-01 12:00:00.000] [INFO] CrabeLoader v1.2.0 initialized (built now, commit ccc, loaded as CrabeLoader.asi)."
        ]
        for idx in range(50):
            lines.append(f"[2026-01-01 12:00:{idx % 60:02d}.000] [ERROR] unique error #{idx}")
        lines.append("")

        with tempfile.TemporaryDirectory() as tmp:
            log_path = pathlib.Path(tmp) / "loader.log"
            log_path.write_text("\n".join(lines), encoding="utf-8")

            for cap in (1, 5, 12):
                code, out, err = _run_cli([str(log_path), "--max-lines", str(cap)])
                self.assertEqual(code, 0, err)
                emitted = out.splitlines()
                self.assertLessEqual(len(emitted), cap)
                if cap >= 2:
                    self.assertIn("omitted", emitted[-1])

            bad_code, _, bad_err = _run_cli([str(log_path), "--max-lines", "0"])
            self.assertEqual(bad_code, 2)
            self.assertIn("--max-lines", bad_err)

    def test_missing_log_file_returns_nonzero(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            missing = pathlib.Path(tmp) / "does_not_exist.log"
            code, out, err = _run_cli([str(missing)])
            self.assertEqual(code, 2)
            self.assertEqual(out, "")
            self.assertIn("log file not found", err)

    def test_optional_diagnostics_jsonl_and_missing_diagnostics(self) -> None:
        log_content = "\n".join(
            [
                "[2026-01-01 12:00:00.000] [INFO] CrabeLoader v1.2.0 initialized (built now, commit ccc, loaded as CrabeLoader.asi).",
                "[2026-01-01 12:00:01.000] [INFO] Loader: initialized against profile 'di3_gold'.",
                "",
            ]
        )
        diag_content = "\n".join(
            [
                '{"timestamp": "2026-01-01T12:00:01Z", "level": "INFO", "event": "mod_loaded"}',
                '{"timestamp": "2026-01-01T12:00:02Z", "level": "WARNING", "event": "frame_spike"}',
                '{"timestamp": "2026-01-01T12:00:03Z", "level": "ERROR", "event": "hook_fail", "message": "target busy"}',
                '{"timestamp": "2026-01-01T12:00:04Z", "level": "ERROR", "event": "hook_fail", "message": "target busy"}',
                "not valid json",
                "[1, 2, 3]",
                "",
            ]
        )
        with tempfile.TemporaryDirectory() as tmp:
            log_path = pathlib.Path(tmp) / "loader.log"
            diag_path = pathlib.Path(tmp) / "diagnostics.jsonl"
            log_path.write_text(log_content, encoding="utf-8")
            diag_path.write_text(diag_content, encoding="utf-8")

            code, out, err = _run_cli([str(log_path), "--diagnostics", str(diag_path)])
            self.assertEqual(code, 0, err)
            self.assertIn("Diagnostics (diagnostics.jsonl): 4 record(s), 1 invalid", out)
            self.assertIn("errors=2, warnings=1, non_object=1", out)
            self.assertIn("hook_fail [x2]", out)
            self.assertIn("error: hook_fail: target busy [x2]", out)

            missing_diag = pathlib.Path(tmp) / "missing.jsonl"
            code2, out2, err2 = _run_cli([str(log_path), "--diagnostics", str(missing_diag)])
            self.assertEqual(code2, 0, err2)
            self.assertIn("Diagnostics (missing.jsonl): file not found", out2)

    def test_large_file_tail_read_stops_at_latest_marker(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            log_path = pathlib.Path(tmp) / "huge_loader.log"
            # Write > 3 MiB of earlier sessions so tail reader must traverse chunk boundaries.
            with log_path.open("wb") as fh:
                fh.write(
                    b"[2026-01-01 01:00:00.000] [INFO] CrabeLoader v1.0.0 initialized (old).\r\n"
                )
                filler_line = (
                    b"[2026-01-01 01:00:01.000] [DEBUG] filler line " + b"x" * 100 + b"\r\n"
                )
                for _ in range(25000):
                    fh.write(filler_line)
                fh.write(
                    b"[2026-01-01 09:00:00.000] [INFO] CrabeLoader v1.2.1 initialized (built t, commit h, loaded as CrabeLoader.asi).\r\n"
                )
                fh.write(
                    b"[2026-01-01 09:00:01.000] [ERROR] latest tail error\r\n"
                )

            result = log_summary.read_latest_session_lines(log_path, chunk_size=64 * 1024)
            self.assertTrue(result.found_marker)
            self.assertFalse(result.truncated)
            self.assertEqual(len(result.lines), 2)
            self.assertLess(result.bytes_scanned, result.file_size)
            self.assertIn("latest tail error", result.lines[1])

    def test_empty_and_no_marker_logs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            empty_path = pathlib.Path(tmp) / "empty.log"
            empty_path.write_text("", encoding="utf-8")
            code, out, err = _run_cli([str(empty_path)])
            self.assertEqual(code, 0, err)
            self.assertIn("no session marker found", out)
            self.assertIn("0 line(s) scanned", out)

            plain_path = pathlib.Path(tmp) / "plain.log"
            plain_path.write_text(
                "unstructured line A\nunstructured line A\nunstructured line B\n",
                encoding="utf-8",
            )
            code2, out2, err2 = _run_cli([str(plain_path)])
            self.assertEqual(code2, 0, err2)
            self.assertIn("no session marker found", out2)
            self.assertIn("Other:", out2)
            self.assertIn("unstructured line A [x2]", out2)
            self.assertIn("unstructured line B", out2)


if __name__ == "__main__":
    unittest.main()
