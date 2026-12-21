#!/usr/bin/env python3
"""Unit tests for tools/symbol_indexer.py using a synthetic PE32 image."""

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

import symbol_indexer  # noqa: E402


def _run_cli(args: list[str]) -> tuple[int, str, str]:
    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
        code = symbol_indexer.main(args)
    return code, stdout_buf.getvalue(), stderr_buf.getvalue()


def _pack_section_header(
    name: bytes,
    virtual_size: int,
    virtual_address: int,
    raw_size: int,
    raw_offset: int,
    characteristics: int,
) -> bytes:
    padded_name = name.ljust(8, b"\x00")[:8]
    return struct.pack(
        "<8sIIIIIIHHI",
        padded_name,
        virtual_size,
        virtual_address,
        raw_size,
        raw_offset,
        0,
        0,
        0,
        0,
        characteristics,
    )


def _build_synthetic_pe32(
    image_base: int = 0x00400000,
) -> bytes:
    """Build a minimal valid PE32 image with .text, .rdata, and .data sections.

    Layout:
      Headers: 0x000..0x200
      .text:   raw=0x200, rva=0x1000, size=0x200 (stub ret functions at +0x00, +0x10, +0x20)
      .rdata:  raw=0x400, rva=0x2000, size=0x200
                 +0x00: COL for SampleClass (sig=0, off=0, cdOff=0, pTD, pCHD=0)
                 +0x20: COL_VA pointer (0x00402000)
                 +0x24: VFTable[0] -> 0x00401000
                 +0x28: VFTable[1] -> 0x00401010
                 +0x2C: VFTable[2] -> 0x00401020
                 +0x30: 0x00000000 (terminates VFTable)
                 +0x40: COL for OtherStruct (sig=0, off=4, cdOff=0, pTD, pCHD=0)
                 +0x60: COL_VA pointer (0x00402040)
                 +0x64: VFTable[0] -> 0x00401010
                 +0x68: 0x00000000
      .data:   raw=0x600, rva=0x3000, size=0x200
                 +0x00: TypeDescriptor for .?AVSampleClass@@
                 +0x40: TypeDescriptor for .?AUOtherStruct@Demo@@
    """
    text_rva, rdata_rva, data_rva = 0x1000, 0x2000, 0x3000
    text_raw, rdata_raw, data_raw = 0x200, 0x400, 0x600
    sec_size = 0x200
    size_of_image = 0x4000

    buf = bytearray(0x800)

    # IMAGE_DOS_HEADER
    struct.pack_into("<H", buf, 0x00, 0x5A4D)
    e_lfanew = 0x80
    struct.pack_into("<I", buf, 0x3C, e_lfanew)

    # IMAGE_NT_HEADERS32
    buf[e_lfanew:e_lfanew + 4] = b"PE\x00\x00"
    file_hdr_off = e_lfanew + 4
    opt_size = 224
    struct.pack_into("<HHIIIHH", buf, file_hdr_off, 0x014C, 3, 0, 0, 0, opt_size, 0x0102)

    opt_off = file_hdr_off + 20
    struct.pack_into("<H", buf, opt_off, 0x010B)  # PE32 magic
    struct.pack_into("<I", buf, opt_off + 28, image_base)
    struct.pack_into("<I", buf, opt_off + 56, size_of_image)

    sec_off = opt_off + opt_size
    sections = [
        _pack_section_header(b".text", sec_size, text_rva, sec_size, text_raw, 0x60000020),
        _pack_section_header(b".rdata", sec_size, rdata_rva, sec_size, rdata_raw, 0x40000040),
        _pack_section_header(b".data", sec_size, data_rva, sec_size, data_raw, 0xC0000040),
    ]
    for idx, hdr in enumerate(sections):
        start = sec_off + idx * 40
        buf[start:start + 40] = hdr

    # .text: minimal `ret` opcodes at offsets 0x00, 0x10, 0x20.
    buf[text_raw + 0x00] = 0xC3
    buf[text_raw + 0x10] = 0xC3
    buf[text_raw + 0x20] = 0xC3

    # .data: TypeDescriptors.
    sample_td_rva = data_rva + 0x00
    struct.pack_into("<II", buf, data_raw + 0x00, 0, 0)
    sample_name = b".?AVSampleClass@@\x00"
    buf[data_raw + 0x08:data_raw + 0x08 + len(sample_name)] = sample_name

    other_td_rva = data_rva + 0x40
    struct.pack_into("<II", buf, data_raw + 0x40, 0, 0)
    other_name = b".?AUOtherStruct@Demo@@\x00"
    buf[data_raw + 0x48:data_raw + 0x48 + len(other_name)] = other_name

    # .rdata: COLs and VFTables.
    sample_col_rva = rdata_rva + 0x00
    struct.pack_into(
        "<IIIII",
        buf,
        rdata_raw + 0x00,
        0,
        0,
        0,
        image_base + sample_td_rva,
        0,
    )
    struct.pack_into(
        "<IIIII",
        buf,
        rdata_raw + 0x20,
        image_base + sample_col_rva,
        image_base + text_rva + 0x00,
        image_base + text_rva + 0x10,
        image_base + text_rva + 0x20,
        0,
    )

    other_col_rva = rdata_rva + 0x40
    struct.pack_into(
        "<IIIII",
        buf,
        rdata_raw + 0x40,
        0,
        4,
        0,
        image_base + other_td_rva,
        0,
    )
    struct.pack_into(
        "<III",
        buf,
        rdata_raw + 0x60,
        image_base + other_col_rva,
        image_base + text_rva + 0x10,
        0,
    )

    return bytes(buf)


class SymbolIndexerTests(unittest.TestCase):
    def test_index_find_and_inspect_synthetic_pe32(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            exe_path = pathlib.Path(tmp) / "synthetic.exe"
            db_path = pathlib.Path(tmp) / "symbols.json"
            exe_path.write_bytes(_build_synthetic_pe32())

            code, out, err = _run_cli(["index", "--exe", str(exe_path), "-o", str(db_path)])
            self.assertEqual(code, 0, err)
            self.assertIn("Indexed 2 class(es), 2 vtable(s)", out)
            self.assertTrue(db_path.is_file())

            db = json.loads(db_path.read_text(encoding="utf-8"))
            self.assertEqual(db["image_base"], "0x00400000")
            self.assertIn(".?AVSampleClass@@", db["classes"])
            self.assertIn(".?AUOtherStruct@Demo@@", db["classes"])

            sample = db["classes"][".?AVSampleClass@@"]
            self.assertEqual(sample["name"], "SampleClass")
            self.assertEqual(sample["type_descriptor_rva"], "0x00003000")
            self.assertEqual(len(sample["vtables"]), 1)
            self.assertEqual(sample["vtables"][0]["rva"], "0x00002024")
            self.assertEqual(
                sample["vtables"][0]["slots"],
                ["0x00001000", "0x00001010", "0x00001020"],
            )

            other = db["classes"][".?AUOtherStruct@Demo@@"]
            self.assertEqual(other["name"], "Demo::OtherStruct")
            self.assertEqual(other["vtables"][0]["offset"], 4)

            # Find by case-insensitive substring.
            code, out, err = _run_cli(["find", "--db", str(db_path), "sampleclass", "--limit", "5"])
            self.assertEqual(code, 0, err)
            self.assertIn("[CLASS] SampleClass (.?AVSampleClass@@)", out)
            self.assertIn("0x00002024 (3 slot(s))", out)

            # Find by exact VFTable RVA.
            code, out, err = _run_cli(["find", "--db", str(db_path), "0x2024"])
            self.assertEqual(code, 0, err)
            self.assertIn("vtable -> SampleClass", out)

            # Find by full VA of a slot.
            code, out, err = _run_cli(["find", "--db", str(db_path), "0x00401010"])
            self.assertEqual(code, 0, err)
            self.assertIn("vtable_slot[1] -> SampleClass", out)
            self.assertIn("vtable_slot[0] -> Demo::OtherStruct", out)

            # Inspect with full slot list and capped slot list.
            code, out, err = _run_cli(["inspect", "--db", str(db_path), "SampleClass"])
            self.assertEqual(code, 0, err)
            self.assertIn("VFTable[0]: 0x00002024 (VA 0x00402024)", out)
            self.assertIn("[  2] 0x00001020 (VA 0x00401020)", out)

            code, out, err = _run_cli(
                ["inspect", "--db", str(db_path), "SampleClass", "--max-slots", "2"]
            )
            self.assertEqual(code, 0, err)
            self.assertIn("[  0] 0x00001000", out)
            self.assertIn("[  1] 0x00001010", out)
            self.assertIn("1 more slot(s) omitted", out)

            # Missing class returns exit code 1.
            code, _, err = _run_cli(["inspect", "--db", str(db_path), "DoesNotExist"])
            self.assertEqual(code, 1)
            self.assertIn("class not found", err)

    def test_malformed_pe_rejection(self) -> None:
        valid = _build_synthetic_pe32()
        bad_magic = b"XX" + valid[2:]
        bad_lfanew = bytearray(valid)
        struct.pack_into("<I", bad_lfanew, 0x3C, 0xFFFFFF)
        bad_pe_sig = bytearray(valid)
        bad_pe_sig[0x80:0x84] = b"NOPE"
        bad_machine = bytearray(valid)
        struct.pack_into("<H", bad_machine, 0x84, 0x8664)  # x64 instead of PE32 x86
        bad_opt_magic = bytearray(valid)
        struct.pack_into("<H", bad_opt_magic, 0x98, 0x020B)  # PE32+ magic
        truncated_section = valid[:-10]

        cases = [
            ("too_short", b"MZ"),
            ("bad_dos_magic", bad_magic),
            ("bad_lfanew", bytes(bad_lfanew)),
            ("bad_pe_sig", bytes(bad_pe_sig)),
            ("bad_machine", bytes(bad_machine)),
            ("bad_opt_magic", bytes(bad_opt_magic)),
            ("truncated_section", truncated_section),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            for label, payload in cases:
                with self.subTest(case=label):
                    bad_path = pathlib.Path(tmp) / f"{label}.exe"
                    out_path = pathlib.Path(tmp) / f"{label}.json"
                    bad_path.write_bytes(payload)
                    code, _, err = _run_cli(["index", "--exe", str(bad_path), "-o", str(out_path)])
                    self.assertEqual(code, 2)
                    self.assertTrue(err.strip())
                    self.assertFalse(out_path.exists())

    def test_find_limit_and_missing_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            exe_path = pathlib.Path(tmp) / "synthetic.exe"
            db_path = pathlib.Path(tmp) / "symbols.json"
            exe_path.write_bytes(_build_synthetic_pe32())
            code, _, err = _run_cli(["index", "--exe", str(exe_path), "-o", str(db_path)])
            self.assertEqual(code, 0, err)

            code, out, err = _run_cli(["find", "--db", str(db_path), "a", "--limit", "1"])
            self.assertEqual(code, 0, err)
            self.assertEqual(len(out.strip().splitlines()), 1)

            code, _, err = _run_cli(["find", "--db", str(db_path), "SampleClass", "--limit", "0"])
            self.assertEqual(code, 2)
            self.assertIn("--limit", err)

            missing = pathlib.Path(tmp) / "missing.exe"
            code, _, err = _run_cli(["index", "--exe", str(missing), "-o", str(db_path)])
            self.assertEqual(code, 2)
            self.assertIn("not found", err)


if __name__ == "__main__":
    unittest.main()
