#!/usr/bin/env python3
"""Unit tests for validate-ps4-package-metadata.py."""
from __future__ import annotations

import importlib.util
import struct
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

TOOLS = Path(__file__).resolve().parents[1] / "tools"
MODULE_PATH = TOOLS / "validate-ps4-package-metadata.py"
SPEC = importlib.util.spec_from_file_location("validate_ps4_package_metadata", MODULE_PATH)
if SPEC is None or SPEC.loader is None:
    raise RuntimeError(f"Unable to load validator module from {MODULE_PATH}")
validator = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(validator)


def make_sfo() -> bytes:
    entries = [
        ("APP_TYPE", 0x0404, struct.pack("<I", 1)),
        ("TITLE", 0x0204, b"APEX TransLayer\x00"),
        ("TITLE_ID", 0x0204, b"APTL00001\x00"),
        ("CONTENT_ID", 0x0204, b"IV0000-APTL00001_00-APEXTRANS0000000\x00"),
        ("CATEGORY", 0x0204, b"gd\x00"),
        ("APP_VER", 0x0204, b"0.7.21\x00"),
        ("VERSION", 0x0204, b"0.7.21\x00"),
    ]
    index_end = 20 + len(entries) * 16
    key_table = bytearray()
    data_table = bytearray()
    indexes = bytearray()
    for key, fmt, value in entries:
        key_rel = len(key_table)
        key_table.extend(key.encode("utf-8") + b"\x00")
        data_rel = len(data_table)
        data_table.extend(value)
        indexes.extend(struct.pack("<HHIII", key_rel, fmt, len(value), len(value), data_rel))
    key_offset = index_end
    data_offset = key_offset + len(key_table)
    header = struct.pack("<4sIIII", b"\x00PSF", 0x00000101, key_offset, data_offset, len(entries))
    return header + indexes + key_table + data_table


def make_fself() -> bytes:
    header = struct.pack(
        "<IBBBB IHHQHH",
        validator.SELF_MAGIC, 0, 1, 1, 0, validator.SELF_KEY_TYPE,
        0x20, 0x150, 0x1000, 2, 0x32,
    )
    return header + bytes(0x1000 - len(header))


class PackageMetadataTests(unittest.TestCase):
    def test_valid_param_sfo(self) -> None:
        validator.validate_param_sfo_bytes(make_sfo())

    def test_wrong_title_id_is_rejected(self) -> None:
        data = make_sfo().replace(b"APTL00001\x00", b"BADID0001\x00")
        with self.assertRaises(validator.ValidationError):
            validator.validate_param_sfo_bytes(data)

    def test_truncated_sfo_is_rejected(self) -> None:
        with self.assertRaises(validator.ValidationError):
            validator.parse_param_sfo(b"\x00PSF")

    def test_valid_fself_header(self) -> None:
        validator.validate_fself_bytes(make_fself())

    def test_wrong_fself_magic_is_rejected(self) -> None:
        data = bytearray(make_fself())
        data[0:4] = b"BAD!"
        with self.assertRaises(validator.ValidationError):
            validator.validate_fself_bytes(bytes(data))

    def test_cli_files_validate(self) -> None:
        with TemporaryDirectory() as temp:
            root = Path(temp)
            eboot = root / "eboot.bin"
            sfo = root / "param.sfo"
            eboot.write_bytes(make_fself())
            sfo.write_bytes(make_sfo())
            validator.validate_fself(eboot)
            validator.validate_param_sfo(sfo)


if __name__ == "__main__":
    unittest.main()
