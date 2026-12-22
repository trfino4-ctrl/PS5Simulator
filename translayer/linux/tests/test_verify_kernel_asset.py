import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))

from verify_kernel_asset import VerificationError, load_baseline, verify_asset


class VerifyKernelAssetTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp_dir = tempfile.TemporaryDirectory()
        self.root = Path(self.temp_dir.name)
        self.asset = self.root / "kernel.bin"
        self.payload = b"test-kernel-data"
        self.asset.write_bytes(self.payload)
        self.manifest = self.root / "profile.json"
        baseline = {
            "asset_name": "kernel.bin",
            "asset_url": "https://example.invalid/kernel.bin",
            "asset_size_bytes": len(self.payload),
            "sha256": hashlib.sha256(self.payload).hexdigest(),
        }
        self.manifest.write_text(
            json.dumps({"kernel": {"baseline": baseline}}),
            encoding="utf-8",
        )

    def tearDown(self) -> None:
        self.temp_dir.cleanup()

    def test_accepts_matching_file(self) -> None:
        baseline = load_baseline(self.manifest)
        self.assertEqual(verify_asset(self.asset, baseline), hashlib.sha256(self.payload).hexdigest())

    def test_rejects_wrong_size(self) -> None:
        baseline = load_baseline(self.manifest)
        baseline["asset_size_bytes"] += 1
        with self.assertRaisesRegex(VerificationError, "Size mismatch"):
            verify_asset(self.asset, baseline)

    def test_rejects_wrong_hash(self) -> None:
        baseline = load_baseline(self.manifest)
        baseline["sha256"] = "0" * 64
        with self.assertRaisesRegex(VerificationError, "SHA-256 mismatch"):
            verify_asset(self.asset, baseline)

    def test_rejects_invalid_manifest_hash(self) -> None:
        data = json.loads(self.manifest.read_text(encoding="utf-8"))
        data["kernel"]["baseline"]["sha256"] = "not-a-hash"
        self.manifest.write_text(json.dumps(data), encoding="utf-8")
        with self.assertRaisesRegex(VerificationError, "64 lowercase hexadecimal"):
            load_baseline(self.manifest)


if __name__ == "__main__":
    unittest.main()
