"""Host checks for the read-only recovery tool. Run from the repository root."""
import contextlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.recover_storage import FRAME, recover


def record(control):
    data = FRAME.pack(b"c:1", b"Ada", b"hello", b"2 hops", b"Channel", 100, 42, 4,
                      0x3144434D, control, 1, 1 - control, control, *([0] * 11))
    return data[:-4] + zlib.crc32(data[:-4]).to_bytes(4, "little")


class RecoveryTest(unittest.TestCase):
    def test_skips_damage_and_preserves_original(self):
        original = record(0) + bytes(512) + record(1) + b"interrupted"
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "backup.mc1"
            path.write_bytes(original)
            errors = io.StringIO()
            with contextlib.redirect_stderr(errors):
                rows = list(recover(path))
                checkpoints = list(recover(path, True))
            self.assertEqual(len(rows), 1)
            self.assertEqual(rows[0]["flags"], 0)
            self.assertEqual(rows[0]["text"], "hello")
            self.assertEqual(len(checkpoints), 2)
            self.assertTrue(checkpoints[0]["checkpoint"])
            self.assertIn("partial sector", errors.getvalue())
            self.assertIn("checksum mismatch", errors.getvalue())
            self.assertEqual(path.read_bytes(), original)


if __name__ == "__main__":
    unittest.main()
