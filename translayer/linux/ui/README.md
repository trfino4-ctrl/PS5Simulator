# APEX Linux UI

This directory contains the APEX TransLayer Linux launcher frontend.

## Frontend

- Entry point: `index.html`
- No APK/XAPK upload control is included. Packages are expected to arrive through the PS4 FTP service in `/APEX/Games/`.
- The UI expects a local Linux service to expose the API routes below.

## Required local API contract

### `GET /api/library`

Return a JSON array:

```json
[
  {
    "name": "Red Ball 4",
    "filename": "RedBall4.apk",
    "format": "APK",
    "cover": "/covers/red-ball-4.png"
  }
]
```

Only `APK` and `XAPK` formats are displayed. `cover` is optional.

### `GET /api/system`

Optional system telemetry:

```json
{
  "fps": 60,
  "ram_used_mb": 1024,
  "ram_total_mb": 8192
}
```

### `POST /api/launch`

Request body:

```json
{
  "filename": "RedBall4.apk"
}
```

The backend must validate that the filename belongs to the scanned library and then hand it to the Android runtime. The frontend does not execute APK files itself.

## Integration status

The frontend source is committed, but it is not yet part of a bootable PS4 Linux image. The current repository does not yet provide the Linux root filesystem/session launcher or the local HTTP/API service needed to serve this page and connect it to FTP scanning and APKLayer. Do not mark the UI as running on the PS4 until those pieces are built and tested on the Belize target.

The page polls the local library endpoint every five seconds and the system endpoint every three seconds. It contains no file-picker/upload button.
