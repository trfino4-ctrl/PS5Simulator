# APEX Browser integration

APEX uses [OrbisWeb](https://github.com/iHaiDeeZ/OrbisWeb) as its first real PS4 browser engine instead of drawing a fake browser screen. The source is pinned as a Git submodule at commit `fe99bc0cc7aa9cd86466762413559357101c5888`.

## Current integration

- The APEX sidebar has a **BROWSER** page. Press **X** to launch the OrbisWeb companion app (title ID `WISP00001`) through PS4 System Service.
- The browser is a separate PS4 app in this milestone; it is not linked into the APEX executable or rendered inside the APEX framebuffer yet. OrbisWeb must be installed separately.
- Before launch, APEX creates `/data/apks` and atomically updates `/data/Wisp/settings.txt`, preserving other settings while setting `download_folder=/data/apks`.
- OrbisWeb versions with the download-folder setting (v00.29 and later) then save browser downloads to `/data/apks`. When the user exits the browser and returns to APEX, the existing periodic APK scanner detects completed APK/XAPK files.
- If OrbisWeb is not installed or cannot be launched, the BROWSER page shows the launch error.

## Build and licensing

Initialize the browser source with:

```bash
git submodule update --init translayer/browser/orbisweb
```

OrbisWeb has a separate, heavyweight WPE WebKit / GLib / Mesa build. Its own `docs/BUILDING.md` is the source of truth for building its companion PKG. This repository does not yet build or bundle OrbisWeb into the APEX PKG. Keep OrbisWeb's GPL-2.0-or-later license and upstream notices with any distributed browser build; the APEX code remains separately licensed.

## Verification still required

The APEX browser handoff and configuration must pass the PS4 package build, then be tested on a real console. In particular, OrbisWeb launch, HTTPS browsing, APK download completion, and automatic APEX library detection have not yet been verified on firmware 11.50.
