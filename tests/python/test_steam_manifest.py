#!/usr/bin/env python3
"""Unit tests for tools/steam_manifest.py using synthetic protobuf manifests."""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
import pathlib
import struct
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import steam_manifest  # noqa: E402


def _encode_varint(value: int) -> bytes:
    if value < 0:
        raise ValueError("varint must be non-negative")
    out = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        if value:
            out.append(byte | 0x80)
        else:
            out.append(byte)
            return bytes(out)


def _encode_tag(field_number: int, wire_type: int) -> bytes:
    return _encode_varint((field_number << 3) | wire_type)


def _encode_bytes_field(field_number: int, payload: bytes) -> bytes:
    return _encode_tag(field_number, 2) + _encode_varint(len(payload)) + payload


def _encode_varint_field(field_number: int, value: int) -> bytes:
    return _encode_tag(field_number, 0) + _encode_varint(value)


def _build_mapping(
    filename: str,
    size: int,
    flags: int = 0,
    sha_content: bytes = b"",
    extra_fields: bytes = b"",
) -> bytes:
    body = bytearray()
    body += _encode_bytes_field(1, filename.encode("utf-8"))
    body += _encode_varint_field(2, size)
    if flags:
        body += _encode_varint_field(3, flags)
    if sha_content:
        body += _encode_bytes_field(5, sha_content)
    body += extra_fields
    return bytes(body)


def _build_manifest(
    mappings: list[bytes],
    *,
    magic: int = steam_manifest.MANIFEST_PAYLOAD_MAGIC,
    declared_length: int | None = None,
    trailing: bytes = b"",
) -> bytes:
    payload = b"".join(_encode_bytes_field(1, entry) for entry in mappings)
    length = len(payload) if declared_length is None else declared_length
    return struct.pack("<II", magic, length) + payload + trailing


def _sha1(data: bytes) -> bytes:
    return hashlib.sha1(data).digest()


def _run_cli(args: list[str]) -> tuple[int, str, str]:
    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
        code = steam_manifest.main(args)
    return code, stdout_buf.getvalue(), stderr_buf.getvalue()


class SteamManifestTests(unittest.TestCase):
    def test_valid_manifest_list_and_limit(self) -> None:
        alpha = b"ALPHA"
        beta = b"BETA_DATA"
        unknown_field = _encode_tag(6, 2) + _encode_varint(4) + b"\x01\x02\x03\x04"
        manifest_bytes = _build_manifest(
            [
                _build_mapping("assets", 0, flags=0x40),
                _build_mapping("game.exe", len(alpha), sha_content=_sha1(alpha), extra_fields=unknown_field),
                _build_mapping(r"assets\data.bin", len(beta), sha_content=_sha1(beta)),
            ],
            trailing=struct.pack("<II", 0x1F4812BE, 0),
        )
        with tempfile.TemporaryDirectory() as tmp:
            manifest = pathlib.Path(tmp) / "depot.manifest"
            manifest.write_bytes(manifest_bytes)

            code, out, err = _run_cli(["--manifest", str(manifest), "--list", "--limit", "2"])
            self.assertEqual(code, 0, err)
            self.assertIn("entries=3 matched=3 files=2 dirs=1", out)
            self.assertIn("DIR", out)
            self.assertIn("game.exe", out)
            self.assertNotIn("data.bin", out)
            self.assertIn("... (1 more entries)", out)

    def test_matching_files_pass_full_and_quick(self) -> None:
        exe_data = b"EXECUTABLE_CONTENT"
        bin_data = b"ASSET_CONTENT_12345"
        manifest_bytes = _build_manifest(
            [
                _build_mapping("assets", 0, flags=0x40),
                _build_mapping("game.exe", len(exe_data), sha_content=_sha1(exe_data)),
                _build_mapping(r"assets\pack.bin", len(bin_data), sha_content=_sha1(bin_data)),
            ]
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            manifest = root / "depot.manifest"
            game_dir = root / "game"
            (game_dir / "assets").mkdir(parents=True)
            (game_dir / "game.exe").write_bytes(exe_data)
            (game_dir / "assets" / "pack.bin").write_bytes(bin_data)
            manifest.write_bytes(manifest_bytes)

            code, out, err = _run_cli(["--manifest", str(manifest), "--game-dir", str(game_dir)])
            self.assertEqual(code, 0, err)
            self.assertIn("ok=2 missing=0 mismatched=0", out)
            self.assertIn("skipped_dirs=1", out)
            self.assertIn("result: PASS", out)

            # Corrupt bytes while keeping length identical: --quick passes, full fails.
            (game_dir / "game.exe").write_bytes(b"X" * len(exe_data))
            q_code, q_out, q_err = _run_cli(
                ["--manifest", str(manifest), "--game-dir", str(game_dir), "--quick"]
            )
            self.assertEqual(q_code, 0, q_err)
            self.assertIn("ok=2 missing=0 mismatched=0", q_out)

    def test_missing_size_and_sha1_mismatches_detected(self) -> None:
        ok_data = b"OK_BYTES"
        size_data = b"EXPECTED_SIZE"
        sha_data = b"GOOD_HASH"
        bad_sha_data = b"BAD__HASH"
        self.assertEqual(len(sha_data), len(bad_sha_data))

        manifest_bytes = _build_manifest(
            [
                _build_mapping("ok.txt", len(ok_data), sha_content=_sha1(ok_data)),
                _build_mapping("missing.txt", 10, sha_content=_sha1(b"0123456789")),
                _build_mapping("size.txt", len(size_data), sha_content=_sha1(size_data)),
                _build_mapping("sha.txt", len(sha_data), sha_content=_sha1(sha_data)),
            ]
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            manifest = root / "depot.manifest"
            game_dir = root / "game"
            game_dir.mkdir()
            (game_dir / "ok.txt").write_bytes(ok_data)
            (game_dir / "size.txt").write_bytes(b"SHORT")
            (game_dir / "sha.txt").write_bytes(bad_sha_data)
            manifest.write_bytes(manifest_bytes)

            code, out, err = _run_cli(
                ["--manifest", str(manifest), "--game-dir", str(game_dir), "--json"]
            )
            self.assertEqual(code, 1, err)
            data = json.loads(out)
            self.assertFalse(data["passed"])
            self.assertEqual(data["ok"], 1)
            self.assertEqual(data["missing"], 1)
            self.assertEqual(data["mismatched"], 2)
            reasons = {item["path"]: item["reason"] for item in data["errors"]}
            self.assertEqual(reasons["missing.txt"], "missing")
            self.assertEqual(reasons["size.txt"], "size_mismatch")
            self.assertEqual(reasons["sha.txt"], "sha1_mismatch")

    def test_directory_flag_skipped_even_when_absent(self) -> None:
        manifest_bytes = _build_manifest(
            [
                _build_mapping("empty_dir", 0, flags=0x40),
                _build_mapping("nested/dir", 0, flags=0x41),
            ]
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            manifest = root / "depot.manifest"
            game_dir = root / "game"
            game_dir.mkdir()
            manifest.write_bytes(manifest_bytes)

            code, out, err = _run_cli(
                ["--manifest", str(manifest), "--game-dir", str(game_dir), "--json"]
            )
            self.assertEqual(code, 0, err)
            data = json.loads(out)
            self.assertTrue(data["passed"])
            self.assertEqual(data["checked"], 0)
            self.assertEqual(data["skipped_directories"], 2)
            self.assertEqual(data["missing"], 0)

    def test_include_exclude_max_errors_and_extra(self) -> None:
        file_a = b"AAA"
        file_b = b"BBB"
        manifest_bytes = _build_manifest(
            [
                _build_mapping("bin/a.dll", len(file_a), sha_content=_sha1(file_a)),
                _build_mapping("bin/b.dll", len(file_b), sha_content=_sha1(file_b)),
                _build_mapping("assets/skip.bin", 99, sha_content=_sha1(b"X" * 99)),
            ]
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            manifest = root / "depot.manifest"
            game_dir = root / "game"
            (game_dir / "bin").mkdir(parents=True)
            (game_dir / "bin" / "a.dll").write_bytes(file_a)
            (game_dir / "bin" / "extra.dll").write_bytes(b"EXTRA")
            manifest.write_bytes(manifest_bytes)

            code, out, err = _run_cli(
                [
                    "--manifest",
                    str(manifest),
                    "--game-dir",
                    str(game_dir),
                    "--include",
                    "bin/*.dll",
                    "--exclude",
                    "*/skip.bin",
                    "--check-extra",
                    "--max-errors",
                    "1",
                    "--json",
                ]
            )
            self.assertEqual(code, 1, err)
            data = json.loads(out)
            self.assertEqual(data["ok"], 1)
            self.assertEqual(data["missing"], 1)
            self.assertEqual(data["skipped_filtered"], 1)
            self.assertEqual(data["extra_count"], 1)
            self.assertEqual(data["extra"], ["bin/extra.dll"])

            code_ok, out_ok, err_ok = _run_cli(
                [
                    "--manifest",
                    str(manifest),
                    "--game-dir",
                    str(game_dir),
                    "--include",
                    "bin/*.dll",
                    "--exclude",
                    "bin/b.dll",
                    "--json",
                ]
            )
            self.assertEqual(code_ok, 0, err_ok)
            self.assertTrue(json.loads(out_ok)["passed"])

    def test_bad_magic_truncated_and_oversized_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            game_dir = root / "game"
            game_dir.mkdir()

            bad_magic = root / "bad_magic.manifest"
            bad_magic.write_bytes(_build_manifest([], magic=0xDEADBEEF))
            code, _, err = _run_cli(["--manifest", str(bad_magic), "--game-dir", str(game_dir)])
            self.assertEqual(code, 2)
            self.assertIn("bad manifest magic", err)

            short_header = root / "short_header.manifest"
            short_header.write_bytes(b"\xD0\x17\xF6\x71")
            code, _, err = _run_cli(["--manifest", str(short_header), "--list"])
            self.assertEqual(code, 2)
            self.assertIn("truncated manifest header", err)

            truncated = root / "truncated.manifest"
            truncated.write_bytes(_build_manifest([_build_mapping("a.bin", 1)], declared_length=100))
            code, _, err = _run_cli(["--manifest", str(truncated), "--list"])
            self.assertEqual(code, 2)
            self.assertIn("truncated manifest payload", err)

            oversized = root / "oversized.manifest"
            oversized.write_bytes(
                struct.pack("<II", steam_manifest.MANIFEST_PAYLOAD_MAGIC, 0x7FFFFFFF)
            )
            code, _, err = _run_cli(["--manifest", str(oversized), "--list"])
            self.assertEqual(code, 2)
            self.assertIn("oversized manifest payload", err)

    def test_traversal_path_and_missing_game_dir_rejected(self) -> None:
        manifest_bytes = _build_manifest([_build_mapping("../escape.txt", 1)])
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            manifest = root / "escape.manifest"
            game_dir = root / "game"
            game_dir.mkdir()
            manifest.write_bytes(manifest_bytes)

            code, _, err = _run_cli(["--manifest", str(manifest), "--game-dir", str(game_dir)])
            self.assertEqual(code, 2)
            self.assertIn("escapes game directory", err)

            code, _, err = _run_cli(["--manifest", str(manifest)])
            self.assertEqual(code, 2)
            self.assertIn("--game-dir is required", err)

    def test_max_errors_truncation_reported(self) -> None:
        manifest_bytes = _build_manifest(
            [_build_mapping(f"missing_{i}.bin", 4) for i in range(5)]
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            manifest = root / "depot.manifest"
            game_dir = root / "game"
            game_dir.mkdir()
            manifest.write_bytes(manifest_bytes)

            code, out, err = _run_cli(
                [
                    "--manifest",
                    str(manifest),
                    "--game-dir",
                    str(game_dir),
                    "--max-errors",
                    "2",
                    "--json",
                ]
            )
            self.assertEqual(code, 1, err)
            data = json.loads(out)
            self.assertEqual(data["missing"], 5)
            self.assertEqual(len(data["errors"]), 2)
            self.assertEqual(data["errors_truncated"], 3)


if __name__ == "__main__":
    unittest.main()
