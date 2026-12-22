#!/usr/bin/env python3
"""Local APEX Linux UI/API service.

The service only exposes files from the configured game library and launches
packages through the installed APKLayer CLI. It never accepts arbitrary paths.
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse

ROOT = Path(__file__).resolve().parents[1]
UI_DIR = ROOT / "ui"
GAMES_DIR = Path(os.environ.get("APEX_GAMES_DIR", "/APEX/Games")).resolve()
HOST = os.environ.get("APEX_UI_HOST", "127.0.0.1")
PORT = int(os.environ.get("APEX_UI_PORT", "8765"))
APK_LAYER = os.environ.get("APEXLAYER_BIN", "apklayer")
ALLOWED = {".apk": "APK", ".xapk": "XAPK"}


def library():
    GAMES_DIR.mkdir(parents=True, exist_ok=True)
    items = []
    for path in sorted(GAMES_DIR.iterdir(), key=lambda p: p.name.casefold()):
        if path.is_file() and path.suffix.casefold() in ALLOWED:
            items.append({
                "name": path.stem,
                "filename": path.name,
                "format": ALLOWED[path.suffix.casefold()],
                "size_bytes": path.stat().st_size,
            })
    return items


def system_info():
    used = total = None
    try:
        values = {}
        for line in Path("/proc/meminfo").read_text().splitlines():
            key, raw = line.split(":", 1)
            values[key] = int(raw.strip().split()[0])
        total_kb = values.get("MemTotal")
        available_kb = values.get("MemAvailable")
        if total_kb is not None and available_kb is not None:
            total = total_kb // 1024
            used = (total_kb - available_kb) // 1024
    except (OSError, ValueError, IndexError):
        pass
    return {"ram_used_mb": used, "ram_total_mb": total}


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(UI_DIR), **kwargs)

    def send_json(self, status, payload):
        data = json.dumps(payload).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        route = urlparse(self.path).path
        if route == "/api/library":
            return self.send_json(200, library())
        if route == "/api/system":
            return self.send_json(200, system_info())
        if route == "/api/runtime":
            render_nodes = sorted(str(p) for p in Path("/dev/dri").glob("renderD*"))
            binary = shutil.which(APK_LAYER) or (str(Path(APK_LAYER).resolve()) if Path(APK_LAYER).is_file() else None)
            wayland_name = os.environ.get("WAYLAND_DISPLAY", "")
            runtime_dir = os.environ.get("XDG_RUNTIME_DIR", "")
            wayland_socket = bool(runtime_dir and wayland_name and (Path(runtime_dir) / wayland_name).exists())
            return self.send_json(200, {
                "apklayer_installed": bool(binary),
                "apklayer_binary": binary,
                "wayland_session": bool(wayland_name and wayland_socket),
                "render_nodes": render_nodes,
                "gpu_device_available": bool(render_nodes),
                "ready": bool(binary and wayland_socket and render_nodes),
            })
        if route == "/":
            self.path = "/index.html"
        return super().do_GET()

    def do_POST(self):
        if urlparse(self.path).path != "/api/launch":
            return self.send_json(404, {"error": "not_found"})
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if length < 1 or length > 4096:
                raise ValueError("invalid request size")
            body = json.loads(self.rfile.read(length))
            filename = body.get("filename") if isinstance(body, dict) else None
            if not isinstance(filename, str) or Path(filename).name != filename:
                raise ValueError("invalid filename")
        except (ValueError, json.JSONDecodeError, UnicodeDecodeError) as exc:
            return self.send_json(400, {"error": str(exc)})

        allowed = {item["filename"] for item in library()}
        if filename not in allowed:
            return self.send_json(404, {"error": "package_not_in_library"})
        if Path(filename).suffix.casefold() == ".xapk":
            return self.send_json(501, {
                "error": "xapk_split_install_not_implemented",
                "detail": "XAPK split-package installation is not enabled; use a single APK for now."
            })
        package = (GAMES_DIR / filename).resolve()
        if package.parent != GAMES_DIR or not package.is_file():
            return self.send_json(400, {"error": "invalid_package_path"})
        if shutil.which(APK_LAYER) is None and not Path(APK_LAYER).is_file():
            return self.send_json(503, {"error": "apklayer_not_installed"})
        try:
            # APKLayer documents "run <app.apk>" as install-if-needed then launch.
            proc = subprocess.Popen(
                [APK_LAYER, "run", str(package)],
                cwd=str(ROOT),
                stdin=subprocess.DEVNULL,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                start_new_session=True,
            )
        except OSError as exc:
            return self.send_json(503, {"error": "apklayer_start_failed", "detail": str(exc)})
        return self.send_json(202, {"status": "launch_requested", "pid": proc.pid})

    def log_message(self, fmt, *args):
        print("[apex-ui] " + fmt % args, flush=True)


def main():
    if not UI_DIR.joinpath("index.html").is_file():
        raise SystemExit("APEX UI index.html is missing")
    server = ThreadingHTTPServer((HOST, PORT), Handler)
    print(f"APEX UI listening on http://{HOST}:{PORT}", flush=True)
    print(f"Game library: {GAMES_DIR}", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
