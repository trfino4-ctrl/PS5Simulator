import importlib.util
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    "apex_server", Path(__file__).parents[1] / "service" / "server.py"
)
apex = importlib.util.module_from_spec(spec)
spec.loader.exec_module(apex)


class LibraryTests(unittest.TestCase):
    def test_scans_only_apk_and_xapk(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "Red Ball 4.apk").write_bytes(b"apk")
            (root / "bundle.XAPK").write_bytes(b"xapk")
            (root / "notes.txt").write_text("ignore")
            (root / "nested").mkdir()
            with patch.object(apex, "GAMES_DIR", root):
                rows = apex.library()
            self.assertEqual({x["format"] for x in rows}, {"APK", "XAPK"})
            self.assertIn("Red Ball 4.apk", {x["filename"] for x in rows})

    def test_system_info_has_no_fake_fps(self):
        data = apex.system_info()
        self.assertNotIn("fps", data)


if __name__ == "__main__":
    unittest.main()
