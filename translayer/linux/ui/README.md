# APEX Linux UI

This directory contains the APEX TransLayer Linux launcher frontend.

## Runtime service

The frontend is served by `../service/server.py`. The service provides the
local API and serves this directory at `http://127.0.0.1:8765/` by default.
See [the service README](../service/README.md) for startup instructions and
the systemd unit.

- Entry point: `index.html`
- No APK/XAPK upload control is included. Packages are expected in
  `/APEX/Games/`, delivered by the Linux FTP service or another trusted
  transfer method.
- The backend scans the directory and validates launch requests against the
  discovered package list.

## API contract

- `GET /api/library`: JSON array of APK/XAPK entries with name, filename,
  format and size.
- `GET /api/system`: RAM metrics read from `/proc/meminfo`. FPS is omitted
  until a real frame counter is available.
- `POST /api/launch`: accepts `{"filename":"RedBall4.apk"}` and starts
  `apklayer run /APEX/Games/RedBall4.apk` when the APKLayer CLI is installed.

HTTP 202 confirms only that the APKLayer CLI process was started. It does not
prove that Android booted or that the game rendered successfully.

## Integration status

The frontend and local API service are committed, with a systemd unit and
automated service tests. They are source-level integration only: the current
repository still does not contain a complete PS4 Linux root filesystem,
Wayland session, FTP daemon configuration, APKLayer runtime bundle, or
Belize-tested boot image. Those components must be packaged and validated
before this UI can be described as running on the PS4.
