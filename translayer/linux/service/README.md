# APEX Linux service

This service serves the APEX UI and provides a local JSON API. It uses Python's
standard library only.

## Start

```sh
APEX_GAMES_DIR=/APEX/Games APEX_UI_HOST=127.0.0.1 APEX_UI_PORT=8765 \
  python3 translayer/linux/service/server.py
```

Open `http://127.0.0.1:8765/` on the PS4 Linux desktop. The service creates
the game directory if it does not exist. Put APK/XAPK files there using the
Linux FTP daemon or another trusted file-transfer service.

## Runtime launch

When APKLayer is installed and available as `apklayer` on PATH, the service
runs `apklayer run /absolute/path/to/package.apk`. Override the executable
with `APKLAYER_BIN`. The process is started without a shell; user-provided
filenames are checked against the scanned library and cannot select paths
outside the game directory.

A successful HTTP 202 means the CLI process was started, not that the Android
application booted successfully. Runtime and game compatibility still require
testing on the target Belize hardware.

## API

- `GET /api/library`: scans only top-level `.apk` and `.xapk` files.
- `GET /api/system`: reports RAM from `/proc/meminfo`; FPS is intentionally
  omitted until a real frame counter is connected.
- `POST /api/launch`: accepts JSON `{"filename":"RedBall4.apk"}`.

The service binds to localhost by default. Do not expose it to the LAN without
adding authentication and a deliberate network security review.
