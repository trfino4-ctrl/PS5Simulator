import importlib.util
import json
import unittest
from pathlib import Path

SCRIPT = Path(__file__).parents[1] / "scripts" / "resolve-ps4-platform.py"
spec = importlib.util.spec_from_file_location("ps4_resolver", SCRIPT)
resolver = importlib.util.module_from_spec(spec)
spec.loader.exec_module(resolver)
REGISTRY = json.loads((SCRIPT.parents[1] / "config" / "ps4-platforms.json").read_text())


class PlatformResolverTests(unittest.TestCase):
    def test_detects_explicit_belize_alias(self):
        self.assertEqual(resolver.identify({"model": "Sony PS4 Belize"}, REGISTRY), ["belize"])

    def test_detects_belize_pci_id_range(self):
        self.assertEqual(resolver.identify({"lspci": "03:00.0 System peripheral [0880]: Sony [104d:90ca]"}, REGISTRY), ["belize"])

    def test_detects_baikal_pci_id_range(self):
        self.assertEqual(resolver.identify({"lspci": "00:1f.0 [104d:90d9]"}, REGISTRY), ["baikal"])

    def test_detects_aeolia_exact_and_range_ids(self):
        self.assertEqual(resolver.identify({"lspci": "00:1f.0 [104d:908f]"}, REGISTRY), ["aeolia"])
        self.assertEqual(resolver.identify({"lspci": "00:1f.0 [104d:90a1]"}, REGISTRY), ["aeolia"])

    def test_unknown_is_not_guessed(self):
        self.assertEqual(resolver.identify({"lspci": "00:1f.0 [1234:5678]"}, REGISTRY), [])

    def test_conflicting_signals_remain_ambiguous(self):
        self.assertEqual(resolver.identify({"model": "Belize", "lspci": "[104d:90d9]"}, REGISTRY), ["baikal", "belize"])


if __name__ == "__main__":
    unittest.main()
