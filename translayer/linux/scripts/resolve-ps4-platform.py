#!/usr/bin/env python3
"""Fail-closed PS4 platform detector and kernel-candidate resolver."""
import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
REGISTRY = ROOT / "config" / "ps4-platforms.json"


def read_text(path):
    try:
        return pathlib.Path(path).read_bytes().decode("utf-8", "ignore").replace("\x00", " ").strip()
    except OSError:
        return ""


def collect_signals():
    paths = [
        "/sys/firmware/devicetree/base/model",
        "/sys/firmware/devicetree/base/compatible",
        "/sys/class/dmi/id/board_name",
        "/sys/class/dmi/id/product_name",
        "/proc/cmdline",
    ]
    signals = {p: read_text(p) for p in paths}
    try:
        p = subprocess.run(["lspci", "-nn"], text=True, capture_output=True, timeout=5, check=False)
        signals["lspci"] = p.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        signals["lspci"] = ""
    return signals


def identify(signals, registry):
    haystack = "\n".join(signals.values()).lower()
    hits = []
    # GoldHEN/PS4 diagnostic tools expose hw.sce_subsys_subid as a numeric ID.
    raw_sb_id = signals.get("southbridge_id", "").strip().lower()
    if raw_sb_id:
        try:
            sb_id = int(raw_sb_id, 0)
        except ValueError:
            try:
                sb_id = int(raw_sb_id, 16)
            except ValueError:
                sb_id = None
        if sb_id is not None:
            for key, profile in registry["platforms"].items():
                known_ids = {int(value, 16) for value in profile.get("southbridge_ids", [])}
                if sb_id in known_ids:
                    hits.append(key)

    for key, profile in registry["platforms"].items():
        for alias in profile.get("aliases", []):
            if re.search(r"(?<![a-z0-9])" + re.escape(alias.lower()) + r"(?![a-z0-9])", haystack):
                hits.append(key)
                break
        if key in hits:
            continue
        pci_text = signals.get("lspci", "").lower()
        for pci_range in profile.get("pci_subsystem_ids", []):
            vendor, device_range = pci_range.split(":", 1)
            if "-" in device_range:
                first, last = (int(x, 16) for x in device_range.split("-", 1))
                pattern = re.compile(r"\b" + re.escape(vendor.lower()) + r":([0-9a-f]{4})\b")
                if any(first <= int(m.group(1), 16) <= last for m in pattern.finditer(pci_text)):
                    hits.append(key)
                    break
            elif re.search(r"\b" + re.escape(vendor.lower()) + r":" + re.escape(device_range.lower()) + r"\b", pci_text):
                hits.append(key)
                break
    return sorted(set(hits))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel", help="local kernel candidate to verify against the detected profile")
    parser.add_argument("--json", action="store_true", help="print machine-readable report")
    parser.add_argument("--signals-json", help="read detection signals from a JSON file (for tests; keys may include lspci and platform-identifying sysfs paths)")
    parser.add_argument("--southbridge-id", help="explicit hw.sce_subsys_subid value from the APEX/GoldHEN diagnostic payload (for example 0x30201)")
    args = parser.parse_args()
    registry = json.loads(REGISTRY.read_text(encoding="utf-8"))
    if args.signals_json:
        signals = json.loads(pathlib.Path(args.signals_json).read_text(encoding="utf-8"))
        if not isinstance(signals, dict) or not all(isinstance(k, str) and isinstance(v, str) for k, v in signals.items()):
            parser.error("--signals-json must contain a JSON object with string keys and values")
    else:
        signals = collect_signals()
    if args.southbridge_id:
        signals["southbridge_id"] = args.southbridge_id
    hits = identify(signals, registry)
    report = {"detected_platforms": hits, "signals": signals, "selection": None, "install_allowed": False}
    if len(hits) == 1:
        profile = registry["platforms"][hits[0]]
        report["support_state"] = profile["support_state"]
        asset = profile.get("kernel_asset")
        if profile["support_state"] == "candidate" and asset and args.kernel:
            path = pathlib.Path(args.kernel)
            if path.is_file():
                digest = hashlib.sha256(path.read_bytes()).hexdigest()
                size = path.stat().st_size
                valid = digest == asset["sha256"] and size == asset["size_bytes"]
                report["selection"] = {"platform": hits[0], "kernel": str(path), "sha256": digest, "size_bytes": size, "integrity_ok": valid}
                report["install_allowed"] = False
                report["next_step"] = "Candidate integrity verified. Manual bootloader-specific installation and exact-CUH boot validation are still required."
        else:
            report["next_step"] = "No validated local kernel candidate is registered for automatic installation."
    elif len(hits) > 1:
        report["support_state"] = "ambiguous"
        report["next_step"] = "Conflicting platform identifiers; refusing kernel selection."
    else:
        report["support_state"] = "unknown"
        report["next_step"] = "No authoritative platform codename exposed. Refusing kernel selection; collect board identifiers."
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print("APEX PS4 platform resolver")
        print("Detected:", ", ".join(hits) if hits else "unknown")
        print("Support:", report["support_state"])
        print("Install allowed:", "yes" if report["install_allowed"] else "no")
        print(report.get("next_step", ""))
    return 0 if len(hits) == 1 else 2


if __name__ == "__main__":
    sys.exit(main())
