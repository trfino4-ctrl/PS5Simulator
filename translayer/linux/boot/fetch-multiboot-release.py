#!/usr/bin/env python3
"""Fetch and stage the pinned PS4 Multiboot release for APEX."""
from __future__ import annotations
import argparse, hashlib, json, shutil, sys, urllib.error, urllib.request
from pathlib import Path

RELEASE = "v1.5.0-beta.10"
BASE = f"https://github.com/blue0x1/PS4-Multiboot/releases/download/{RELEASE}"
ASSETS = {
 "bzImage": ("c820e78ecf171c4a4c8740f2c5c0540b4b8024e183ffa3655560ecda922ee2e8", "data/linux/boot/bzImage", "PS4 Linux kernel"),
 "initramfs.cpio.gz": ("6c9cfe3cbccd60276547d5fcd0f94d97b1aee09146fc504a25881a344a866263", "data/linux/boot/initramfs.cpio.gz", "PS4 Multiboot initramfs and installer menu"),
 "bootargs.txt": ("88fcdd2c160cf2f396371ffcb5f66722844b071129fd4f38ffc2b57e3fbc47d7", "data/linux/boot/bootargs.txt", "PS4 Linux kernel arguments"),
 "linux-2048mb.bin": ("e89480d660b43c2948607837d4fc9e53b00d0837306bbf5f120a3e61f1ddb176", "data/payloads/linux-2048mb.bin", "GoldHEN Linux boot payload for firmware 5.05–14.00"),
 "linux-2048mb-14.02.bin": ("f34b82691e6fa04f68af95e8be9d8b891109f054f0e85c1f8e7d579b6bcc0cdb", "data/payloads/linux-2048mb-14.02.bin", "GoldHEN Linux boot payload for firmware 14.02 only"),
 "ps4-mesa.tar.xz": ("8303213f51e8eb43c5f6f811e9f94beb4ad0ae3d7c4ef7d38d1a5286c5683076", "user/home/ps4-mesa.tar.xz", "Optional PS4 GPU Mesa userspace bundle"),
}

def download(url: str, dest: Path) -> None:
    req = urllib.request.Request(url, headers={"User-Agent": "APEX-TransLayer-build/1"})
    with urllib.request.urlopen(req, timeout=180) as response, dest.open("wb") as out:
        if response.status != 200: raise RuntimeError(f"HTTP {response.status}: {url}")
        shutil.copyfileobj(response, out)

def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""): h.update(chunk)
    return h.hexdigest()

def main() -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--output", type=Path, default=Path("dist/apex-ps4-multiboot"))
    root = p.parse_args().output.resolve()
    root.mkdir(parents=True, exist_ok=True)
    records = []
    for name, (expected, relpath, role) in ASSETS.items():
        target = root / relpath
        target.parent.mkdir(parents=True, exist_ok=True)
        tmp = target.with_name(target.name + ".download")
        url = f"{BASE}/{name}"
        print(f"Downloading {name}...")
        download(url, tmp)
        actual = digest(tmp)
        if actual != expected:
            tmp.unlink(missing_ok=True)
            raise RuntimeError(f"SHA-256 mismatch for {name}: expected {expected}, got {actual}")
        tmp.replace(target)
        records.append({"name": name, "path": relpath, "sha256": actual, "role": role,
                        "bytes": target.stat().st_size, "source": url})
        print(f"Verified {name}: {actual}")
    license_path = root / "UPSTREAM-LICENSE-GPL-2.0"
    download(f"https://raw.githubusercontent.com/blue0x1/PS4-Multiboot/{RELEASE}/LICENSE", license_path)
    manifest = {
      "schema_version": 1, "project": "APEX TransLayer",
      "upstream": "https://github.com/blue0x1/PS4-Multiboot", "upstream_release": RELEASE,
      "firmware": {"standard_payload": "5.05–14.00", "firmware_14_02_payload": "14.02 only",
                   "user_firmware": "11.50", "user_payload": "linux-2048mb.bin"},
      "install_layout": "PS4 filesystem-relative paths; preserve existing files and back up before replacement",
      "assets": records
    }
    (root / "apex-multiboot-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    (root / "UPSTREAM-NOTICES.txt").write_text(
      "PS4 Multiboot by Chokri Hammedi (blue0x1), GPL-2.0.\nRelease: " + RELEASE +
      "\nSource: https://github.com/blue0x1/PS4-Multiboot\n"
      "The upstream kernel, initramfs, payload and Mesa bundle retain their respective licenses. "
      "This directory contains unmodified release assets; see UPSTREAM-LICENSE-GPL-2.0.\n",
      encoding="utf-8")
    print(f"Staged {len(records)} verified assets in {root}")
    return 0

if __name__ == "__main__":
    try: raise SystemExit(main())
    except (OSError, urllib.error.URLError, RuntimeError) as e:
        print(f"ERROR: {e}", file=sys.stderr)
        raise SystemExit(1)
