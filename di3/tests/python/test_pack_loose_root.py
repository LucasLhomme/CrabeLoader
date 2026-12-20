import sys
import tempfile
import unittest
from pathlib import Path
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from pack_loose_root import build


class LooseRootTest(unittest.TestCase):
    def test_patch(self):
        with tempfile.TemporaryDirectory() as work:
            old, new, out = (Path(work) / name for name in ("old", "new", "patch.zip"))
            for folder in (old, new):
                (folder / "realms").mkdir(parents=True)
                (folder / "same.bent").write_bytes(b"same")
            (old / "removed.oct").write_bytes(b"old")
            (old / "realms/a.oct").write_bytes(b"old")
            (new / "realms/a.oct").write_bytes(b"new")
            (new / "realms/b.ibuf").write_bytes(b"extra")
            build(old, new, out, "Mod")
            with ZipFile(out) as patch:
                self.assertEqual(patch.namelist(), ["Mod/loose_root/realms/a.oct",
                                                   "Mod/loose_root/realms/b.ibuf"])
                self.assertEqual(patch.read(patch.namelist()[0]), b"new")
            with self.assertRaises(FileExistsError):
                build(old, new, out, "Mod")
            with self.assertRaises(ValueError):
                build(old, new, out, "../escape")
            (new / "invalid.mtb").write_bytes(b"invalid")
            with self.assertRaises(ValueError):
                build(old, new, out, "Mod")


if __name__ == "__main__":
    unittest.main()
