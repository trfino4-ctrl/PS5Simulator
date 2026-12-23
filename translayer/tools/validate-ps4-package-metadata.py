#!/usr/bin/env python3
"""Validate the PS4 fSELF header and the source PARAM.SFO before PKG creation.

This checks container structure and package identity only. It does not claim
that a fake-signed homebrew package will launch on physical PS4 hardware.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

SELF_MAGIC = 0x1D3D154F
SELF_KEY_TYPE = 0x0101
EXPECTED_STRINGS = {
    "TITLE": "APEX TransLayer",
    "TITLE_ID": "APTL00001",
    "CONTENT_ID": "IV0000-APTL00001_00-APEXTRANS0000000",
    "CATEGORY": "gd",
    "APP_VER": "0.7.21",
    "VERSION": "0.7.21",
}


class ValidationError(ValueError):
    """Raised when a PS4 executable or PARAM.SFO fails validation."""


def parse_param_sfo(data: bytes) -> dict[str, tuple[int, bytes]]:
    if len(data) < 20:
        raise ValidationError("PARAM.SFO is shorter than its 20-byte header")

    magic, _version, key_offset, data_offset, count = struct.unpack_from(
        "<4sIIII", data, 0
    )
    if magic != b"\x00PSF":
        raise ValidationError(f"invalid PARAM.SFO magic: {magic!r}")

    index_end = 20 + count * 16
    if count == 0 or index_end > len(data):
        raise ValidationError("PARAM.SFO index table is empty or truncated")
    if not (index_end <= key_offset <= data_offset <= len(data)):
        raise ValidationError("PARAM.SFO key/data table offsets are invalid")

    result: dict[str, tuple[int, bytes]] = {}
    for index in range(count):
        key_rel, fmt, value_len, max_len, value_rel = struct.unpack_from(
            "<HHIII", data, 20 + index * 16
        )
        key_start = key_offset + key_rel
        if key_start < key_offset or key_start >= data_offset:
            raise ValidationError(f"PARAM.SFO key {index} offset is out of range")

        key_end = data.find(b"\x00", key_start, data_offset)
        if key_end < 0:
            raise ValidationError(f"PARAM.SFO key {index} is not NUL-terminated")
        try:
            key = data[key_start:key_end].decode("utf-8", "strict")
        except UnicodeDecodeError as exc:
            raise ValidationError(f"PARAM.SFO key {index} is not valid UTF-8") from exc
        if not key:
            raise ValidationError(f"PARAM.SFO key {index} is empty")
        if key in result:
            raise ValidationError(f"PARAM.SFO contains duplicate key {key!r}")
        if value_len > max_len:
            raise ValidationError(f"PARAM.SFO value length exceeds max length for {key}")

        value_start = data_offset + value_rel
        value_end = value_start + value_len
        if value_start < data_offset or value_end > len(data):
            raise ValidationError(f"PARAM.SFO value for {key} is out of range")

        result[key] = (fmt, data[value_start:value_end])

    return result


def validate_param_sfo_bytes(data: bytes) -> None:
    entries = parse_param_sfo(data)

    missing = sorted(set(EXPECTED_STRINGS) - entries.keys())
    if missing:
        raise ValidationError("PARAM.SFO is missing required keys: " + ", ".join(missing))

    for key, expected in EXPECTED_STRINGS.items():
        fmt, raw_value = entries[key]
        if fmt != 0x0204:
            raise ValidationError(f"PARAM.SFO {key} must use the UTF-8 string format")
        try:
            actual = raw_value.rstrip(b"\x00").decode("utf-8", "strict")
        except UnicodeDecodeError as exc:
            raise ValidationError(f"PARAM.SFO {key} is not valid UTF-8") from exc
        if actual != expected:
            raise ValidationError(
                f"PARAM.SFO {key} mismatch: expected {expected!r}, got {actual!r}"
            )

    if "APP_TYPE" not in entries:
        raise ValidationError("PARAM.SFO is missing APP_TYPE")
    app_type_format, app_type_data = entries["APP_TYPE"]
    if app_type_format != 0x0404 or len(app_type_data) != 4:
        raise ValidationError("PARAM.SFO APP_TYPE must be a 4-byte integer")
    if struct.unpack("<I", app_type_data)[0] != 1:
        raise ValidationError("PARAM.SFO APP_TYPE must be 1 for a game application")


def validate_param_sfo(path: Path) -> None:
    validate_param_sfo_bytes(path.read_bytes())


def validate_fself_bytes(data: bytes) -> None:
    if len(data) < 0x20:
        raise ValidationError("eboot.bin is shorter than the PS4 SELF header")

    magic, version, mode, endian, _attributes, key_type, header_size, meta_size, file_size, entries, _flags = (
        struct.unpack_from("<IBBBB IHHQHH", data, 0)
    )
    if magic != SELF_MAGIC:
        raise ValidationError(
            f"eboot.bin has wrong SELF magic: 0x{magic:08x}, expected 0x{SELF_MAGIC:08x}"
        )
    if version != 0 or mode != 1 or endian != 1:
        raise ValidationError(
            f"unexpected SELF header mode/version/endianness: {mode}/{version}/{endian}"
        )
    if key_type != SELF_KEY_TYPE:
        raise ValidationError(f"unexpected SELF key type: 0x{key_type:04x}")
    if header_size < 0x20 or header_size > len(data):
        raise ValidationError(f"SELF header size is out of range: {header_size}")
    if file_size < header_size or file_size > len(data):
        raise ValidationError(
            f"SELF declared file size is out of range: {file_size} (actual {len(data)})"
        )
    if entries == 0 or meta_size == 0:
        raise ValidationError("SELF header has no metadata entries")


def validate_fself(path: Path) -> None:
    validate_fself_bytes(path.read_bytes())


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--eboot", type=Path, required=True)
    parser.add_argument("--param-sfo", type=Path, required=True)
    args = parser.parse_args()

    try:
        if not args.eboot.is_file() or args.eboot.stat().st_size == 0:
            raise ValidationError(f"missing or empty eboot: {args.eboot}")
        if not args.param_sfo.is_file() or args.param_sfo.stat().st_size == 0:
            raise ValidationError(f"missing or empty PARAM.SFO: {args.param_sfo}")
        validate_fself(args.eboot)
        validate_param_sfo(args.param_sfo)
    except (OSError, ValidationError, struct.error) as exc:
        print(f"PS4 package metadata validation failed: {exc}", file=sys.stderr)
        return 1

    print("PS4 fSELF header: valid structural header")
    print("PARAM.SFO: valid structure and expected APEX TransLayer identity")
    print("Note: these checks do not replace a real-PS4 launch test")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
