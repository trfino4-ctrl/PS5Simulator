# APKLayer evaluation for APEX TransLayer (Orbis)

## Decision

Use APKLayer as the primary non-ACL Android-runtime reference for the next APEX runtime-port investigation. Keep this work on the separate `apklayer-orbis-port` branch; do not merge it into the foundation branch until the port is proven.

Upstream is pinned as a source submodule at commit `234b97aa5c8ef8498fa8c3340c2d1edf7590ffe2`. This is a reproducible source reference, not a PS4 binary or a claim of Orbis compatibility.

## Why APKLayer

The upstream project has a substantially broader demonstrated app set than the other non-ACL candidates reviewed. Its architecture combines:
- DEX-to-JVM conversion (`dex2jvm`) and an Android framework on the JVM;
- Android native userspace libraries and services, including SurfaceFlinger and Binder;
- ARM64-to-x86_64 native translation based on Berberis;
- graphics, media, audio and device backends behind host interfaces;
- tested applications including Unity games.

These are useful architectural pieces for APEX's goal of running general APK/XAPK apps, not only a single demo title.

## Hard compatibility boundary

Upstream APKLayer targets Linux hosts and relies on Linux/Wayland, GBM/DRM, EGL/GLES, PipeWire/GStreamer, host JVM/JDK 25, Linux process interfaces and its Android userspace bundle. A PS4 Orbis application targets OpenOrbis/FreeBSD-derived interfaces and PS4 graphics/audio/input services. The upstream executable, shared libraries, runtime bundle or Flatpak cannot be copied into a PS4 PKG and expected to run.

Therefore this branch does not link APKLayer's Linux binaries into the PS4 executable and does not package a fake `.prx`. The current APEX ART-provider PRX interface remains an integration boundary only.

## Port work required before execution

1. Build a minimal JVM/ART execution proof on the actual Orbis toolchain; verify class loading, JNI and thread/runtime support.
2. Port or replace the Android native userspace dependencies and process/syscall assumptions for Orbis.
3. Implement an Orbis graphics backend for Android surfaces (using APEX's GNM path), plus audio and controller/input bridges.
4. Port the ARM64-to-x86_64 translator and validate generated code, memory permissions, signals/exceptions and JNI calls on PS4.
5. Connect APK install/manifest/DEX/native-library preparation to the existing APEX boot pipeline.
6. Only after the above works, build and test a real `libapex_art.prx` on PS4 and run Red Ball 4 as the first game test.

## Licensing

APKLayer is licensed under AGPL-3.0-or-later; its upstream repository also describes a commercial licensing option. Keeping it as a Git submodule preserves a clear source boundary and does not copy its files into APEX. Before copying, linking, distributing or combining any APKLayer code with APEX, review AGPL source-distribution obligations and the project's existing licensing model. Preserve its LICENSE, NOTICE and third-party notices when working with its source.

## Current status

- [x] Pin upstream source as a Git submodule.
- [x] Record the Orbis compatibility boundary and port plan.
- [ ] Build any APKLayer component for Orbis.
- [ ] Implement the Orbis runtime provider.
- [ ] Produce and validate a real PS4 PRX.
- [ ] Run Red Ball 4 through the full APK boot flow.

No runtime execution support is claimed until the unchecked items are completed and tested.
