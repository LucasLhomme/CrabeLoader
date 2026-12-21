#!/usr/bin/env python3
"""Unit tests for tools/asset_validator.py using unittest and temporary files."""

from __future__ import annotations

import contextlib
import io
import json
import pathlib
import struct
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import asset_validator  # noqa: E402


def _run_cli(args: list[str]) -> tuple[int, str, str]:
    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
        code = asset_validator.main(args)
    return code, stdout_buf.getvalue(), stderr_buf.getvalue()


def _build_dct(
    version: int,
    entries: list[tuple[int, int]],
    strings: bytes = b"hello\x00world\x00",
    magic: int = asset_validator.DCT_MAGIC,
) -> bytes:
    header = struct.pack("<IIII", magic, version, len(entries), len(strings))
    table = b"".join(struct.pack("<II", key, offset) for key, offset in entries)
    return header + table + strings


def _build_dds(
    width: int = 64,
    height: int = 64,
    dw_caps3: int = 0,
    fourcc: bytes = b"DXT5",
    dxgi_format: int | None = None,
) -> bytes:
    header = struct.pack(
        "<4s7I44s2I4s5I5I",
        b"DDS ",
        124,
        0x000A1007,
        height,
        width,
        width * height,
        0,
        1,
        b"\x00" * 44,
        32,
        0x4,
        fourcc,
        0,
        0,
        0,
        0,
        0,
        0x401008,
        0,
        dw_caps3,
        0,
        0,
    )
    assert len(header) == 128
    payload = b"\x00" * 64
    if fourcc == b"DX10":
        fmt = 71 if dxgi_format is None else dxgi_format
        dx10 = struct.pack("<IIIII", fmt, 3, 0, 1, 0)
        return header + dx10 + payload
    return header + payload


def _build_mtb() -> bytes:
    buf = bytearray(80)
    buf[0:4] = b"MTB\x00"
    struct.pack_into("<I", buf, 4, 1)
    buf[8:12] = b"MATP"
    struct.pack_into("<I", buf, 48, 0x00010000)
    return bytes(buf)


def _build_sx() -> bytes:
    return b"SLNG" + struct.pack("<III", 1, 32, 0) + (b"\x01" * 32)


class DctValidationTests(unittest.TestCase):
    def test_valid_pc_dct_passes(self) -> None:
        base_offset = 16 + 2 * 8
        data = _build_dct(
            asset_validator.DCT_VERSION_PC,
            [(0x12345678, base_offset), (0, 0)],
            strings=b"Play\x00",
        )
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "valid.dct"
            path.write_bytes(data)
            code, out, err = _run_cli([str(path)])
            self.assertEqual(code, 0, out + err)
            self.assertIn("0 error(s), 0 warning(s)", out)

    def test_console_version_flagged_as_error(self) -> None:
        base_offset = 16 + 2 * 8
        data = _build_dct(
            asset_validator.DCT_VERSION_CONSOLE,
            [(0x11111111, base_offset), (0, 0)],
            strings=b"Quit\x00",
        )
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "console.dct"
            path.write_bytes(data)
            code, out, _ = _run_cli([str(path)])
            self.assertEqual(code, 1)
            self.assertIn("DCT_CONSOLE_VERSION", out)

    def test_truncated_and_full_table_dct_flagged(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            truncated = pathlib.Path(tmp) / "truncated.dct"
            truncated.write_bytes(struct.pack("<IIII", asset_validator.DCT_MAGIC, 0x2000, 10, 0))
            code_trunc, out_trunc, _ = _run_cli([str(truncated)])
            self.assertEqual(code_trunc, 1)
            self.assertIn("DCT_TABLE_TRUNCATED", out_trunc)

            base_offset = 16 + 2 * 8
            full_data = _build_dct(
                asset_validator.DCT_VERSION_PC,
                [(0x11111111, base_offset), (0x22222222, base_offset + 2)],
                strings=b"A\x00B\x00",
            )
            full = pathlib.Path(tmp) / "full.dct"
            full.write_bytes(full_data)
            code_full, out_full, _ = _run_cli([str(full)])
            self.assertEqual(code_full, 1)
            self.assertIn("DCT_TABLE_FULL", out_full)

    def test_oob_string_offset_and_bad_magic_flagged(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            oob_data = _build_dct(
                asset_validator.DCT_VERSION_PC,
                [(0x1234, 99999), (0, 0)],
                strings=b"ok\x00",
            )
            oob = pathlib.Path(tmp) / "oob.dct"
            oob.write_bytes(oob_data)
            code_oob, out_oob, _ = _run_cli([str(oob)])
            self.assertEqual(code_oob, 1)
            self.assertIn("DCT_STRING_OFFSET_OOB", out_oob)

            bad_magic = pathlib.Path(tmp) / "bad.dct"
            bad_magic.write_bytes(_build_dct(0x2000, [(0, 0)], magic=0xDEADBEEF))
            code_bad, out_bad, _ = _run_cli([str(bad_magic)])
            self.assertEqual(code_bad, 1)
            self.assertIn("DCT_BAD_MAGIC", out_bad)


class ContainerValidationTests(unittest.TestCase):
    def test_empty_mtb_tbody_sx_flagged(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            for name in ("empty.mtb", "empty.tbody", "empty.sx"):
                path = pathlib.Path(tmp) / name
                path.write_bytes(b"")
                code, out, _ = _run_cli([str(path)])
                self.assertEqual(code, 1, name)
                self.assertIn("EMPTY_FILE", out, name)

    def test_valid_synthetic_assets_pass(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "icon.mtb").write_bytes(_build_mtb())
            (root / "raw.tbody").write_bytes(_build_dds())
            (root / "prefixed.tbody").write_bytes(b"\x01" * 16 + _build_dds())
            (root / "script.sx").write_bytes(_build_sx())
            base_offset = 16 + 2 * 8
            (root / "strings.dct").write_bytes(
                _build_dct(0x2000, [(0x42, base_offset), (0, 0)], strings=b"Menu\x00")
            )

            code, out, err = _run_cli([str(root), "--strict", "--scaleform"])
            self.assertEqual(code, 0, out + err)
            self.assertIn("5 file(s) checked, 0 error(s), 0 warning(s)", out)


class DdsScaleformTests(unittest.TestCase):
    def test_linear_dds_passes_scaleform_strict(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "ui_linear.dds"
            path.write_bytes(_build_dds(dw_caps3=0))
            code, out, err = _run_cli([str(path), "--scaleform", "--strict"])
            self.assertEqual(code, 0, out + err)

    def test_caps3_srgb_warned_and_fixed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "ui_srgb.dds"
            path.write_bytes(_build_dds(dw_caps3=1))

            # Without --strict: warning reported, exit 0.
            code_warn, out_warn, _ = _run_cli([str(path), "--scaleform"])
            self.assertEqual(code_warn, 0)
            self.assertIn("DDS_SCALEFORM_SRGB_CAPS3", out_warn)

            # With --strict: warning promotes exit code to 2.
            code_strict, out_strict, _ = _run_cli([str(path), "--scaleform", "--strict"])
            self.assertEqual(code_strict, 2)
            self.assertIn("DDS_SCALEFORM_SRGB_CAPS3", out_strict)

            # Repair clears dwCaps3 bit 0 at offset 116.
            code_fix, out_fix, _ = _run_cli([str(path), "--scaleform", "--fix-scaleform-srgb"])
            self.assertEqual(code_fix, 0)
            self.assertIn("DDS_SCALEFORM_SRGB_FIXED", out_fix)
            repaired_caps3 = struct.unpack_from("<I", path.read_bytes(), 116)[0]
            self.assertEqual(repaired_caps3, 0)

            # Subsequent strict check is clean.
            code_after, out_after, _ = _run_cli([str(path), "--scaleform", "--strict"])
            self.assertEqual(code_after, 0, out_after)

    def test_dx10_srgb_format_warned(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "dx10_srgb.dds"
            path.write_bytes(_build_dds(fourcc=b"DX10", dxgi_format=72))
            code, out, _ = _run_cli([str(path), "--scaleform", "--strict"])
            self.assertEqual(code, 2)
            self.assertIn("DDS_SCALEFORM_SRGB_DXGI", out)
            self.assertIn("DXGI_FORMAT_BC1_UNORM_SRGB", out)

    def test_json_output_structure(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            (root / "ok.dds").write_bytes(_build_dds(dw_caps3=0))
            (root / "bad.sx").write_bytes(b"")

            code, out, err = _run_cli([str(root), "--json", "--scaleform"])
            self.assertEqual(code, 1, err)
            payload = json.loads(out)
            self.assertEqual(payload["files_checked"], 2)
            self.assertEqual(payload["errors"], 1)
            self.assertEqual(payload["warnings"], 0)
            self.assertEqual(len(payload["results"]), 2)
            by_type = {entry["asset_type"]: entry for entry in payload["results"]}
            self.assertEqual(by_type["dds"]["errors"], 0)
            self.assertEqual(by_type["sx"]["errors"], 1)
            self.assertEqual(by_type["sx"]["findings"][0]["code"], "EMPTY_FILE")


if __name__ == "__main__":
    unittest.main()
