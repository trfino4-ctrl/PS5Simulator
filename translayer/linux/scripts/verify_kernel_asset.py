#!/usr/bin/env python3
"""Verify a downloaded PS4 kernel asset against an APEX profile manifest."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import Any


class VerificationError(ValueError):
    """Raised when an external kernel asset does not match its manifest."""


def load_baseline(manifest_path: Path) -> dict[str, Any]:
    try:
        data = json.loads(manifest_path.read_text(encoding="utf-8"))
        baseline = data["kernel"]["baseline"]
    except (OSError, json.JSONDecodeError, KeyError, TypeError) as exc:
        raise VerificationError(f"Invalid profile manifest: {exc}") from exc

    expected_size = baseline.get("asset_size_bytes")
    expected_sha = baseline.get("sha256")
    if not isinstance(expected_size, int) or expected_size <= 0:
        raise VerificationError("Manifest asset_size_bytes must be a positive integer.")
    if not isinstance(expected_sha, str) or not re.fullmatch(r"[0-9a-f]{64}", expected_sha):
        raise VerificationError("Manifest sha256 must be 64 lowercase hexadecimal characters.")
    if not baseline.get("asset_name") or not baseline.get("asset_url"):
        raise VerificationError("Manifest must declare asset_name and asset_url.")
    return baseline


def verify_asset(asset_path: Path, baseline: dict[str, Any]) -> str:
    if not asset_path.is_file():
        raise VerificationError(f"Kernel asset does not exist: {asset_path}")

    actual_size = asset_path.stat().st_size
    expected_size = baseline["asset_size_bytes"]
    if actual_size != expected_size:
        raise VerificationError(
            f"Size mismatch: expected {expected_size} bytes, got {actual_size} bytes."
        )

    digest = hashlib.sha256()
    with asset_path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)

    actual_sha = digest.hexdigest()
    expected_sha = baseline["sha256"]
    if actual_sha != expected_sha:
        raise VerificationError(
            f"SHA-256 mismatch: expected {expected_sha}, got {actual_sha}."
        )

    return actual_sha


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--file", required=True, type=Path)
    args = parser.parse_args()

    try:
        baseline = load_baseline(args.manifest)
        digest = verify_asset(args.file, baseline)
    except VerificationError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    print(f"Verified {baseline['asset_name']}")
    print(f"Size: {baseline['asset_size_bytes']} bytes")
    print(f"SHA-256: {digest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
