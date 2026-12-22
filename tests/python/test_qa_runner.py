#!/usr/bin/env python3
"""Unit tests for tools/qa_runner.py using unittest, tempfile, and mocks."""

from __future__ import annotations

import contextlib
import io
import os
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import qa_runner  # noqa: E402


def _run_cli(args: list[str]) -> tuple[int, str, str]:
    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
        code = qa_runner.main(args)
    return code, stdout_buf.getvalue(), stderr_buf.getvalue()


def _make_dummy_exe(directory: pathlib.Path, name: str = "sample_app.exe") -> pathlib.Path:
    exe_path = directory / name
    exe_path.write_bytes(b"")
    return exe_path


class QaRunnerTests(unittest.TestCase):
    def test_argument_parsing_and_defaults(self) -> None:
        parser = qa_runner.build_arg_parser()
        args = parser.parse_args(["--exe", "game.exe"])
        self.assertEqual(args.exe, "game.exe")
        self.assertIsNone(args.cwd)
        self.assertEqual(args.timeout, 60.0)
        self.assertEqual(args.desktop_name, "CrabeQA_Hidden")
        self.assertIsNone(args.steam_appid)
        self.assertFalse(args.visible)
        self.assertFalse(args.dry_run)
        self.assertIsNone(args.log)
        self.assertEqual(args.extra_args, [])

        custom = parser.parse_args(
            [
                "--exe",
                "game.exe",
                "--cwd",
                "work",
                "--timeout",
                "12.5",
                "--desktop-name",
                "CustomDesk",
                "--steam-appid",
                "123456",
                "--visible",
                "--dry-run",
                "--log",
                "loader.log",
                "--extra-arg",
                "-windowed",
                "--extra-arg=-nosound",
            ]
        )
        self.assertEqual(custom.cwd, "work")
        self.assertEqual(custom.timeout, 12.5)
        self.assertEqual(custom.desktop_name, "CustomDesk")
        self.assertEqual(custom.steam_appid, "123456")
        self.assertTrue(custom.visible)
        self.assertTrue(custom.dry_run)
        self.assertEqual(custom.log, "loader.log")
        self.assertEqual(custom.extra_args, ["-windowed", "-nosound"])

    def test_missing_executable_refused_cleanly(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            missing_exe = pathlib.Path(tmp) / "does_not_exist.exe"
            with mock.patch.object(qa_runner, "run_on_desktop") as mock_run:
                code, out, err = _run_cli(["--exe", str(missing_exe)])
                mock_run.assert_not_called()
            self.assertEqual(code, 2)
            self.assertEqual(out, "")
            self.assertIn("executable not found", err)

    def test_invalid_arguments_refused_cleanly(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            exe = _make_dummy_exe(pathlib.Path(tmp))
            for extra in (
                ["--timeout", "0"],
                ["--timeout", "-5"],
                ["--steam-appid", "abc"],
                ["--desktop-name", "   "],
                ["--cwd", str(pathlib.Path(tmp) / "no_such_dir")],
            ):
                code, _, err = _run_cli(["--exe", str(exe), *extra])
                self.assertEqual(code, 2, f"expected exit 2 for {extra}")
                self.assertIn("qa_runner:", err)

    def test_already_running_process_refuses_without_launching(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            exe = _make_dummy_exe(pathlib.Path(tmp), "dummy_game.exe")
            with (
                mock.patch.object(
                    qa_runner, "find_running_pids_by_name", return_value=[4242, 5151]
                ) as mock_find,
                mock.patch.object(qa_runner, "run_on_desktop") as mock_run,
            ):
                code, out, err = _run_cli(["--exe", str(exe)])
                mock_find.assert_called_once_with("dummy_game.exe")
                mock_run.assert_not_called()
            self.assertEqual(code, 3)
            self.assertEqual(out, "")
            self.assertIn("already running", err)
            self.assertIn("4242", err)
            self.assertIn("5151", err)

    def test_dry_run_prints_plan_without_calling_create_process(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = pathlib.Path(tmp)
            exe = _make_dummy_exe(tmp_dir, "dummy_app.exe")
            log_path = tmp_dir / "loader.log"
            fake_kernel32 = mock.MagicMock()
            fake_user32 = mock.MagicMock()

            with (
                mock.patch.object(qa_runner, "find_running_pids_by_name", return_value=[]),
                mock.patch.object(
                    qa_runner, "_load_win32_apis", return_value=(fake_kernel32, fake_user32)
                ),
            ):
                code, out, err = _run_cli(
                    [
                        "--exe",
                        str(exe),
                        "--timeout",
                        "45",
                        "--steam-appid",
                        "987654",
                        "--log",
                        str(log_path),
                        "--extra-arg",
                        "-test",
                        "--dry-run",
                    ]
                )

            fake_kernel32.CreateProcessW.assert_not_called()
            fake_user32.CreateDesktopW.assert_not_called()
            self.assertFalse((tmp_dir / qa_runner.STEAM_APPID_FILENAME).exists())
            self.assertEqual(code, 0, err)
            self.assertIn("dry-run launch plan", out)
            self.assertIn("hidden desktop 'CrabeQA_Hidden'", out)
            self.assertIn("987654", out)
            self.assertIn("-test", out)

    def test_steam_appid_created_and_removed_when_absent(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cwd = pathlib.Path(tmp)
            appid_file = cwd / qa_runner.STEAM_APPID_FILENAME
            self.assertFalse(appid_file.exists())

            with qa_runner.managed_steam_appid(cwd, "123456") as created:
                self.assertTrue(created)
                self.assertTrue(appid_file.is_file())
                self.assertEqual(appid_file.read_text(encoding="ascii"), "123456\n")

            self.assertFalse(appid_file.exists())

    def test_steam_appid_cleanup_runs_on_exception(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cwd = pathlib.Path(tmp)
            appid_file = cwd / qa_runner.STEAM_APPID_FILENAME

            with self.assertRaises(RuntimeError):
                with qa_runner.managed_steam_appid(cwd, "123456") as created:
                    self.assertTrue(created)
                    raise RuntimeError("boom")

            self.assertFalse(appid_file.exists())

    def test_steam_appid_preserves_preexisting_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cwd = pathlib.Path(tmp)
            appid_file = cwd / qa_runner.STEAM_APPID_FILENAME
            appid_file.write_text("999999\n", encoding="ascii")

            with qa_runner.managed_steam_appid(cwd, "123456") as created:
                self.assertFalse(created)
                self.assertEqual(appid_file.read_text(encoding="ascii"), "999999\n")

            self.assertTrue(appid_file.is_file())
            self.assertEqual(appid_file.read_text(encoding="ascii"), "999999\n")

    def test_steam_env_restores_previous_or_removes(self) -> None:
        original = os.environ.pop("SteamAppId", None)
        try:
            with qa_runner.managed_steam_env("111111"):
                self.assertEqual(os.environ.get("SteamAppId"), "111111")
            self.assertNotIn("SteamAppId", os.environ)

            os.environ["SteamAppId"] = "222222"
            with qa_runner.managed_steam_env("333333"):
                self.assertEqual(os.environ.get("SteamAppId"), "333333")
            self.assertEqual(os.environ.get("SteamAppId"), "222222")
        finally:
            if original is None:
                os.environ.pop("SteamAppId", None)
            else:
                os.environ["SteamAppId"] = original

    def test_log_summary_integration_on_exit(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = pathlib.Path(tmp)
            exe = _make_dummy_exe(tmp_dir, "dummy_app.exe")
            log_path = tmp_dir / "loader.log"
            log_path.write_text(
                "\n".join(
                    [
                        "[2026-01-01 12:00:00.001] [INFO] CrabeLoader v1.2.0 initialized (built now, commit abc, loaded as CrabeLoader.asi).",
                        "[2026-01-01 12:00:01.000] [ERROR] QA_TEST_ERROR",
                        "",
                    ]
                ),
                encoding="utf-8",
            )
            fake_result = qa_runner.RunResult(
                pid=9999,
                exit_code=0,
                timed_out=False,
                closed_gracefully=True,
                terminated=False,
            )

            with (
                mock.patch.object(qa_runner, "find_running_pids_by_name", return_value=[]),
                mock.patch.object(qa_runner, "run_on_desktop", return_value=fake_result),
            ):
                code, out, err = _run_cli(["--exe", str(exe), "--log", str(log_path)])

            self.assertEqual(code, 0, err)
            self.assertIn("PID 9999 exited (exit_code=0)", out)
            self.assertIn("Log summary: loader.log", out)
            self.assertIn("QA_TEST_ERROR", out)


if __name__ == "__main__":
    unittest.main()
