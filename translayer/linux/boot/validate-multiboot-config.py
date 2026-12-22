#!/usr/bin/env python3
"""Validate APEX's PS4 Multiboot integration metadata."""
import json
import sys
from pathlib import Path

CONFIG = Path(__file__).with_name("ps4-multiboot-sources.json")


def main() -> int:
    data = json.loads(CONFIG.read_text(encoding="utf-8"))
    assert data["schema_version"] == 1
    assert data["upstream"]["license"] == "GPL-2.0"
    assert data["upstream"]["integration"] == "pinned-release-assets-plus-goldhen-payload-handoff"
    assert set(data["platforms"]) == {"aeolia", "belize", "baikal", "belize2"}
    seen = set()
    for family, platform in data["platforms"].items():
        ids = platform["southbridge_ids"]
        if not ids:
            raise ValueError(f"{family}: no Southbridge IDs")
        for value in ids:
            number = int(value, 16)
            if number in seen:
                raise ValueError(f"duplicate Southbridge ID: {value}")
            seen.add(number)
    required = {"bzImage", "initramfs.cpio.gz", "bootargs.txt", "linux-2048mb.bin", "ps4-mesa.tar.xz"}
    if set(data["required_boot_files"]) != required:
        raise ValueError("unexpected boot file contract")
    print(f"OK: {len(data['platforms'])} platform families, {len(seen)} IDs")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (AssertionError, KeyError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        raise SystemExit(1)
