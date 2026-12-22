#!/usr/bin/env python3
"""Unit tests for tools/convert_dct.py using synthetic DCT binaries."""

from __future__ import annotations

import contextlib
import io
import pathlib
import struct
import sys
import tempfile
import unittest
import warnings

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import convert_dct  # noqa: E402


def _build_console_dct(
    slots: list[tuple[int, str] | None],
    *,
    magic: int = convert_dct.DCT_MAGIC,
    ver: int = convert_dct.DCT_VER_CONSOLE,
    seed: int = 0xD08BD2D1,
    tbl_off: int = 11,
    kcase: int = 1,
) -> bytes:
    tbl_start = convert_dct.TBL_OFF_BASE + tbl_off
    pool_start = tbl_start + len(slots) * convert_dct.ENTRY_CONSOLE_SIZE
    pool = bytearray()
    offsets: dict[bytes, int] = {}
    table = bytearray()

    for idx, slot in enumerate(slots):
        if slot is None:
            table.extend(struct.pack(convert_dct.ENTRY_CONSOLE_FMT, 0, 0))
            continue
        key_hash, text = slot
        encoded = text.encode("utf-8") + b"\x00"
        str_pos = offsets.get(encoded)
        if str_pos is None:
            str_pos = pool_start + len(pool)
            offsets[encoded] = str_pos
            pool.extend(encoded)
        entry_pos = tbl_start + idx * convert_dct.ENTRY_CONSOLE_SIZE
        rel_off = str_pos - (entry_pos + convert_dct.ENTRY_TEXT_OFF_DELTA)
        table.extend(struct.pack(convert_dct.ENTRY_CONSOLE_FMT, key_hash, rel_off))

    header = struct.pack(convert_dct.HEADER_CONSOLE_FMT, magic, ver, seed, tbl_off, len(slots), kcase)
    return header + bytes(table) + bytes(pool)


def _build_pc_dct(
    slots: list[tuple[int, str] | None],
    *,
    seed: int = 0x99FC0D82,
    kcase: int = 1,
) -> bytes:
    pool_start = convert_dct.HEADER_PC_SIZE + len(slots) * convert_dct.ENTRY_PC_SIZE
    pool = bytearray()
    table = bytearray()
    for idx, slot in enumerate(slots):
        if slot is None:
            table.extend(struct.pack(convert_dct.ENTRY_PC_FMT, 0, 0, 0))
            continue
        key_hash, text = slot
        str_pos = pool_start + len(pool)
        pool.extend(text.encode("utf-8") + b"\x00")
        entry_pos = convert_dct.HEADER_PC_SIZE + idx * convert_dct.ENTRY_PC_SIZE
        rel_off = str_pos - (entry_pos + convert_dct.ENTRY_TEXT_OFF_DELTA)
        table.extend(struct.pack(convert_dct.ENTRY_PC_FMT, key_hash, rel_off, 0))
    header = struct.pack(
        convert_dct.HEADER_PC_FMT,
        convert_dct.DCT_MAGIC,
        convert_dct.DCT_VER_PC,
        seed,
        convert_dct.PC_TBL_OFF,
        len(slots),
        kcase,
        0,
        0,
    )
    return header + bytes(table) + bytes(pool)


def _read_pc_entries(data: bytes) -> tuple[tuple[int, ...], list[tuple[int, str] | None]]:
    header = struct.unpack_from(convert_dct.HEADER_PC_FMT, data, 0)
    magic, ver, _seed, tbl_off, size, _kcase, _meta_off, _num_meta = header
    assert magic == convert_dct.DCT_MAGIC
    assert ver == convert_dct.DCT_VER_PC
    tbl_start = convert_dct.TBL_OFF_BASE + tbl_off
    pool_start = tbl_start + size * convert_dct.ENTRY_PC_SIZE
    entries: list[tuple[int, str] | None] = []
    for i in range(size):
        pos = tbl_start + i * convert_dct.ENTRY_PC_SIZE
        key_hash, text_off, meta_off = struct.unpack_from(convert_dct.ENTRY_PC_FMT, data, pos)
        if key_hash == 0 and text_off == 0 and meta_off == 0:
            entries.append(None)
            continue
        assert meta_off == 0
        str_addr = pos + convert_dct.ENTRY_TEXT_OFF_DELTA + text_off
        assert pool_start <= str_addr < len(data)
        nul = data.find(b"\x00", str_addr)
        assert nul >= str_addr
        entries.append((key_hash, data[str_addr:nul].decode("utf-8")))
    return header, entries


def _run_cli(args: list[str]) -> tuple[int, str, str]:
    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
        code = convert_dct.main(args)
    return code, stdout_buf.getvalue(), stderr_buf.getvalue()


class ConvertDctTests(unittest.TestCase):
    def test_roundtrip_console_to_pc_preserves_header_strings_and_empty_slots(self) -> None:
        slots: list[tuple[int, str] | None] = [
            (0x11111111, "Hello, world!"),
            None,
            (0x22222222, "Café & résumé"),
            (0x33333333, "Hello, world!"),
            None,
        ]
        src = _build_console_dct(slots, seed=0x12345678, kcase=1)
        out, stats = convert_dct.convert_dct_bytes(src, remap_buttons=False)

        header, decoded = _read_pc_entries(out)
        self.assertEqual(header[0], convert_dct.DCT_MAGIC)
        self.assertEqual(header[1], 0x2000)
        self.assertEqual(header[2], 0x12345678)
        self.assertEqual(header[3], 19)
        self.assertEqual(header[4], len(slots))
        self.assertEqual(header[5], 1)
        self.assertEqual(header[6], 0)
        self.assertEqual(header[7], 0)

        self.assertEqual(decoded, slots)
        self.assertIsNone(decoded[1])
        self.assertIsNone(decoded[4])
        empty_raw = struct.unpack_from(convert_dct.ENTRY_PC_FMT, out, 32 + 12)
        self.assertEqual(empty_raw, (0, 0, 0))

        self.assertFalse(stats.unchanged)
        self.assertEqual(stats.source_version, 0x3000)
        self.assertEqual(stats.target_version, 0x2000)
        self.assertEqual(stats.table_size, 5)
        self.assertEqual(stats.entry_count, 3)
        self.assertEqual(stats.empty_slots, 2)
        self.assertEqual(stats.unique_strings, 2)

    def test_button_tag_remapping_on_and_off(self) -> None:
        all_tags = (
            "Press cbi_buttonCross cbi_buttonCircle cbi_buttonSquare cbi_buttonTriangle "
            "cbi_buttonL1 cbi_buttonR1 cbi_buttonL2 cbi_buttonR2 "
            "cbi_buttonL3 cbi_buttonR3 cbi_buttonOptions cbi_buttonShare cbi_buttontouchPad"
        )
        expected = (
            "Press cbi_buttonA cbi_buttonB cbi_buttonX cbi_buttonY "
            "cbi_buttonLB cbi_buttonRB cbi_buttonLT cbi_buttonRT "
            "cbi_buttonLS cbi_buttonRS cbi_buttonStart cbi_buttonBack cbi_buttonBack"
        )
        src = _build_console_dct(
            [
                (0x10101010, all_tags),
                (0x20202020, '<img src="img://cbi_buttonTouchpad" width="24"/>'),
                None,
            ]
        )

        remapped, stats = convert_dct.convert_dct_bytes(src, remap_buttons=True)
        _, decoded = _read_pc_entries(remapped)
        self.assertEqual(decoded[0], (0x10101010, expected))
        self.assertEqual(decoded[1], (0x20202020, '<img src="img://cbi_buttonBack" width="24"/>'))
        self.assertEqual(stats.remapped_tags, 14)

        untouched, stats_off = convert_dct.convert_dct_bytes(src, remap_buttons=False)
        _, decoded_off = _read_pc_entries(untouched)
        self.assertEqual(decoded_off[0], (0x10101010, all_tags))
        self.assertEqual(decoded_off[1], (0x20202020, '<img src="img://cbi_buttonTouchpad" width="24"/>'))
        self.assertEqual(stats_off.remapped_tags, 0)

    def test_v2000_idempotency(self) -> None:
        pc_src = _build_pc_dct([(0xAAAA0001, "Keep cbi_buttonCross"), None])
        out, stats = convert_dct.convert_dct_bytes(pc_src, remap_buttons=True, strict=True)
        self.assertEqual(out, pc_src)
        self.assertTrue(stats.unchanged)
        self.assertEqual(stats.source_version, 0x2000)
        self.assertEqual(stats.target_version, 0x2000)

        console_src = _build_console_dct([(0xBBBB0002, "Hello"), None])
        first, _ = convert_dct.convert_dct_bytes(console_src)
        second, second_stats = convert_dct.convert_dct_bytes(first)
        self.assertEqual(second, first)
        self.assertTrue(second_stats.unchanged)

    def test_validation_rejects_malformed_inputs(self) -> None:
        with self.assertRaisesRegex(ValueError, "Truncated DCT header"):
            convert_dct.convert_dct_bytes(b"DICT\x00\x30")

        bad_magic = struct.pack(convert_dct.HEADER_CONSOLE_FMT, 0xDEADBEEF, 0x3000, 1, 11, 1, 1)
        with self.assertRaisesRegex(ValueError, "Invalid DCT magic"):
            convert_dct.convert_dct_bytes(bad_magic)

        bad_ver = struct.pack(convert_dct.HEADER_CONSOLE_FMT, convert_dct.DCT_MAGIC, 0x4000, 1, 11, 1, 1)
        with self.assertRaisesRegex(ValueError, "Unsupported DCT version"):
            convert_dct.convert_dct_bytes(bad_ver)

        trunc_pc = struct.pack(convert_dct.HEADER_CONSOLE_FMT, convert_dct.DCT_MAGIC, 0x2000, 1, 19, 1, 1)
        with self.assertRaisesRegex(ValueError, "Truncated PC DCT header"):
            convert_dct.convert_dct_bytes(trunc_pc)

        trunc_table = struct.pack(convert_dct.HEADER_CONSOLE_FMT, convert_dct.DCT_MAGIC, 0x3000, 1, 11, 4, 1)
        with self.assertRaisesRegex(ValueError, "Truncated DCT hash table"):
            convert_dct.convert_dct_bytes(trunc_table)

        oob_header = struct.pack(convert_dct.HEADER_CONSOLE_FMT, convert_dct.DCT_MAGIC, 0x3000, 1, 11, 2, 1)
        oob_table = struct.pack(convert_dct.ENTRY_CONSOLE_FMT, 0x12345678, 999) + struct.pack(
            convert_dct.ENTRY_CONSOLE_FMT, 0, 0
        )
        with self.assertRaisesRegex(ValueError, "out of range"):
            convert_dct.convert_dct_bytes(oob_header + oob_table + b"ok\x00")

        unterminated = oob_header + struct.pack(convert_dct.ENTRY_CONSOLE_FMT, 0x12345678, 11) + struct.pack(
            convert_dct.ENTRY_CONSOLE_FMT, 0, 0
        ) + b"nope"
        with self.assertRaisesRegex(ValueError, "NUL terminator"):
            convert_dct.convert_dct_bytes(unterminated)

    def test_zero_empty_slots_warns_or_fails_strict(self) -> None:
        full_src = _build_console_dct([(0x11111111, "Only entry")])

        with warnings.catch_warnings(record=True) as caught:
            warnings.simplefilter("always")
            out, stats = convert_dct.convert_dct_bytes(full_src, strict=False)
        self.assertEqual(stats.empty_slots, 0)
        self.assertEqual(len(caught), 1)
        self.assertIn("zero empty", str(caught[0].message))
        _, decoded = _read_pc_entries(out)
        self.assertEqual(decoded, [(0x11111111, "Only entry")])

        with self.assertRaisesRegex(ValueError, "zero empty"):
            convert_dct.convert_dct_bytes(full_src, strict=True)

    def test_cli_output_no_remap_strict_in_place_and_batch(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            src = root / "sample.dct"
            dst = root / "out.dct"
            src.write_bytes(_build_console_dct([(0x100, "Tap cbi_buttonCircle"), None]))

            code, out, err = _run_cli([str(src), "-o", str(dst), "--no-remap-buttons"])
            self.assertEqual(code, 0, err)
            self.assertIn("Converted", out)
            _, decoded = _read_pc_entries(dst.read_bytes())
            self.assertEqual(decoded[0], (0x100, "Tap cbi_buttonCircle"))

            code_ip, _, err_ip = _run_cli([str(src), "--in-place"])
            self.assertEqual(code_ip, 0, err_ip)
            _, decoded_ip = _read_pc_entries(src.read_bytes())
            self.assertEqual(decoded_ip[0], (0x100, "Tap cbi_buttonB"))

            full_path = root / "full.dct"
            full_path.write_bytes(_build_console_dct([(0x200, "Full table")]))
            code_warn, _, err_warn = _run_cli([str(full_path), "-o", str(root / "full_out.dct")])
            self.assertEqual(code_warn, 0)
            self.assertIn("WARNING:", err_warn)
            self.assertIn("zero empty", err_warn)

            code_strict, _, err_strict = _run_cli(
                [str(full_path), "-o", str(root / "full_strict.dct"), "--strict"]
            )
            self.assertEqual(code_strict, 1)
            self.assertIn("ERROR:", err_strict)

            batch_dir = root / "batch"
            (batch_dir / "nested").mkdir(parents=True)
            console_file = batch_dir / "nested" / "fr.dct"
            pc_file = batch_dir / "en_pc.dct"
            console_file.write_bytes(_build_console_dct([(0x300, "cbi_buttonOptions"), None]))
            pc_file.write_bytes(_build_pc_dct([(0x400, "Already PC"), None]))

            code_batch, out_batch, err_batch = _run_cli(["--batch-dir", str(batch_dir)])
            self.assertEqual(code_batch, 0, err_batch)
            self.assertIn("1 converted, 1 unchanged, 0 failed", out_batch)
            _, batch_decoded = _read_pc_entries(console_file.read_bytes())
            self.assertEqual(batch_decoded[0], (0x300, "cbi_buttonStart"))


if __name__ == "__main__":
    unittest.main()
