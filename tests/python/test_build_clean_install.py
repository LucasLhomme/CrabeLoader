#!/usr/bin/env python3
"""Unit tests for tools/build_clean_install.py using unittest and temporary dirs."""

from __future__ import annotations

import contextlib
import errno
import io
import os
import pathlib
import sys
import tempfile
import unittest
from unittest import mock
import zipfile

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import build_clean_install  # noqa: E402


def _run_cli(args: list[str]) -> tuple[int, str, str]:
    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
        code = build_clean_install.main(args)
    return code, stdout_buf.getvalue(), stderr_buf.getvalue()


def _create_sample_src(src: pathlib.Path) -> None:
    (src / "assets").mkdir(parents=True, exist_ok=True)
    (src / "game.exe").write_bytes(b"VANILLA_EXE")
    (src / "config.ini").write_text("vanilla=1\n", encoding="utf-8")
    (src / "assets" / "data.bin").write_bytes(b"DATA_BYTES")


def _make_zip(zip_path: pathlib.Path, entries: list[tuple[str, bytes]]) -> None:
    with zipfile.ZipFile(zip_path, "w") as zf:
        for name, data in entries:
            zf.writestr(name, data)


class BuildCleanInstallTests(unittest.TestCase):
    def test_hard_link_creation_and_steam_appid(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            dest = root / "clean"
            _create_sample_src(src)
            # Pre-existing vanilla steam_appid.txt must not be overwritten or hard-linked.
            (src / "steam_appid.txt").write_text("999999\n", encoding="ascii")

            code, out, err = _run_cli(["--src", str(src), "--dest", str(dest)])
            self.assertEqual(code, 0, err)
            self.assertIn("linked=3", out)
            self.assertIn("copied=0", out)
            self.assertIn("skipped=1", out)
            self.assertIn("steam_appid.txt: 541670", out)

            self.assertEqual((dest / "steam_appid.txt").read_text(encoding="ascii"), "541670\n")
            self.assertEqual((src / "steam_appid.txt").read_text(encoding="ascii"), "999999\n")

            src_stat = os.stat(src / "game.exe")
            dst_stat = os.stat(dest / "game.exe")
            self.assertTrue(os.path.samefile(src / "game.exe", dest / "game.exe"))
            self.assertEqual(src_stat.st_nlink, 2)
            self.assertEqual(dst_stat.st_nlink, 2)
            self.assertEqual((dest / "assets" / "data.bin").read_bytes(), b"DATA_BYTES")

    def test_cross_volume_fallback_copies_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            dest = root / "clean"
            _create_sample_src(src)

            exdev = OSError(errno.EXDEV, "cross-device link")
            with mock.patch.object(build_clean_install.os, "link", side_effect=exdev) as mocked_link:
                code, out, err = _run_cli(["--src", str(src), "--dest", str(dest)])

            self.assertEqual(code, 0, err)
            self.assertEqual(mocked_link.call_count, 1)
            self.assertIn("linked=0", out)
            self.assertIn("copied=3", out)
            self.assertEqual((dest / "game.exe").read_bytes(), b"VANILLA_EXE")
            self.assertEqual((dest / "assets" / "data.bin").read_bytes(), b"DATA_BYTES")
            self.assertEqual((dest / "steam_appid.txt").read_text(encoding="ascii"), "541670\n")

    def test_custom_steam_appid_and_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            dest = root / "clean"
            _create_sample_src(src)

            bad_code, _, bad_err = _run_cli(
                ["--src", str(src), "--dest", str(dest), "--steam-appid", "notanumber"]
            )
            self.assertEqual(bad_code, 2)
            self.assertIn("invalid --steam-appid", bad_err)
            self.assertFalse(dest.exists())

            code, out, err = _run_cli(
                ["--src", str(src), "--dest", str(dest), "--steam-appid", "12345"]
            )
            self.assertEqual(code, 0, err)
            self.assertIn("steam_appid.txt: 12345", out)
            self.assertEqual((dest / "steam_appid.txt").read_text(encoding="ascii"), "12345\n")

    def test_mod_zip_overlay_breaks_hard_links(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            dest = root / "clean"
            mod_zip = root / "example_mod.zip"
            _create_sample_src(src)
            _make_zip(
                mod_zip,
                [
                    ("config.ini", b"modded=1\n"),
                    ("mods/sample/mod.json", b'{"name":"Sample"}\n'),
                    ("mods/sample/main.lua", b"return true\n"),
                ],
            )

            code, out, err = _run_cli(
                ["--src", str(src), "--dest", str(dest), "--mod-zip", str(mod_zip)]
            )
            self.assertEqual(code, 0, err)
            self.assertIn("overlaid=3", out)
            self.assertIn("config.ini", out)
            self.assertIn("mods/sample/main.lua", out)

            # Overlaid file must not mutate the vanilla source file through the hard link.
            self.assertEqual((dest / "config.ini").read_text(encoding="utf-8"), "modded=1\n")
            self.assertEqual((src / "config.ini").read_text(encoding="utf-8"), "vanilla=1\n")
            self.assertFalse(os.path.samefile(src / "config.ini", dest / "config.ini"))
            self.assertEqual((dest / "mods" / "sample" / "mod.json").read_text(encoding="utf-8"), '{"name":"Sample"}\n')
            # Untouched vanilla files remain hard-linked.
            self.assertTrue(os.path.samefile(src / "game.exe", dest / "game.exe"))

    def test_zip_slip_entries_rejected_before_extraction(self) -> None:
        malicious_names = [
            "../escape.txt",
            "mods/../../escape.txt",
            "..\\windows_escape.txt",
            "/absolute.txt",
            "C:/drive_escape.txt",
        ]
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            _create_sample_src(src)

            for idx, bad_name in enumerate(malicious_names):
                with self.subTest(entry=bad_name):
                    dest = root / f"clean_{idx}"
                    zip_path = root / f"evil_{idx}.zip"
                    _make_zip(zip_path, [("mods/ok.lua", b"ok"), (bad_name, b"evil")])

                    code, _, err = _run_cli(
                        ["--src", str(src), "--dest", str(dest), "--mod-zip", str(zip_path)]
                    )
                    self.assertEqual(code, 2)
                    self.assertTrue(
                        "zip-slip" in err or "absolute" in err or "drive-qualified" in err,
                        err,
                    )
                    self.assertFalse(dest.exists())
                    self.assertFalse((root / "escape.txt").exists())

    def test_zip_symlink_entry_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            dest = root / "clean"
            zip_path = root / "symlink.zip"
            _create_sample_src(src)

            info = zipfile.ZipInfo("mods/link.lua")
            info.external_attr = (0o120777 << 16)
            with zipfile.ZipFile(zip_path, "w") as zf:
                zf.writestr(info, "../secret.txt")

            code, _, err = _run_cli(
                ["--src", str(src), "--dest", str(dest), "--mod-zip", str(zip_path)]
            )
            self.assertEqual(code, 2)
            self.assertIn("symlink", err)
            self.assertFalse(dest.exists())

    def test_refuses_dest_equal_or_inside_src(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            _create_sample_src(src)

            code_eq, _, err_eq = _run_cli(["--src", str(src), "--dest", str(src)])
            self.assertEqual(code_eq, 2)
            self.assertIn("cannot equal or be inside source", err_eq)

            inside = src / "nested" / "clean"
            code_in, _, err_in = _run_cli(["--src", str(src), "--dest", str(inside)])
            self.assertEqual(code_in, 2)
            self.assertIn("cannot equal or be inside source", err_in)
            self.assertFalse(inside.exists())

    def test_non_empty_dest_requires_force(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            dest = root / "clean"
            _create_sample_src(src)
            dest.mkdir()
            (dest / "existing.txt").write_text("keep\n", encoding="utf-8")

            code, _, err = _run_cli(["--src", str(src), "--dest", str(dest)])
            self.assertEqual(code, 2)
            self.assertIn("not empty", err)
            self.assertFalse((dest / "game.exe").exists())

            force_code, force_out, force_err = _run_cli(
                ["--src", str(src), "--dest", str(dest), "--force"]
            )
            self.assertEqual(force_code, 0, force_err)
            self.assertIn("linked=3", force_out)
            self.assertEqual((dest / "existing.txt").read_text(encoding="utf-8"), "keep\n")
            self.assertTrue(os.path.samefile(src / "game.exe", dest / "game.exe"))

    def test_dry_run_makes_no_changes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "vanilla"
            dest = root / "clean"
            mod_zip = root / "overlay.zip"
            _create_sample_src(src)
            _make_zip(mod_zip, [("mods/demo.lua", b"return 1\n")])

            code, out, err = _run_cli(
                ["--src", str(src), "--dest", str(dest), "--mod-zip", str(mod_zip), "--dry-run"]
            )
            self.assertEqual(code, 0, err)
            self.assertIn("[dry-run]", out)
            self.assertIn("linked=3", out)
            self.assertIn("overlaid=1", out)
            self.assertIn("mods/demo.lua", out)
            self.assertFalse(dest.exists())


if __name__ == "__main__":
    unittest.main()
