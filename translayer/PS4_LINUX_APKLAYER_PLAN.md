# APEX TransLayer — PS4 Linux + APKLayer plan

## Decision

The preferred runtime target is now **APKLayer running as a Linux application on the PS4**, rather than trying to load APKLayer as an Orbis PRX.

Keep this work on the separate `apklayer-ps4-linux` branch. Do not merge it into the foundation branch until the Linux boot, graphics, APK launch and controller tests pass on the target console.

## Why this is the simpler route

APKLayer is a Linux Android-application runtime. Its host architecture uses Android userspace libraries and services, a JVM-based Android framework, a graphics path based on GBM/EGL/GLES and Wayland, and host audio/media services. Running it inside PS4 Linux preserves much more of its intended environment than porting all those Linux interfaces to Orbis.

APKLayer has arm64 and x86_64 work. Its own project status says x86_64 is staged but not yet validated on real PC hardware; its public install documentation marks x86_64 packages experimental. Therefore PS4 x86_64 support is a port/test task, not a guaranteed drop-in install.

## Proposed runtime layout

```
PS4 hardware
  └─ compatible PS4 Linux kernel + root filesystem
       ├─ x86_64 userspace
       ├─ Mesa / DRM / GBM / EGL / GLES (and Vulkan if available)
       ├─ Wayland compositor
       ├─ PipeWire / GStreamer audio and media
       ├─ JDK 25
       └─ APKLayer
            ├─ Android framework + services
            ├─ DEX → JVM conversion
            ├─ ARM64 → x86_64 native translation
            └─ Android app windows
                 └─ APEX launcher / game library / PS4 controller mapping
```

APEX should be a Linux launcher/manager around APKLayer, not a fake Android emulator and not an Orbis PRX wrapper. APK install, package validation, split APK handling and runtime launch should be delegated to APKLayer where its interfaces support them.

## PS4-specific prerequisites and risks

1. **Correct Linux kernel for the console hardware.** PS4 Linux kernels are model/southbridge-specific. Confirm the console's exact model and southbridge before choosing an image/kernel.
2. **Firmware/payload compatibility.** Public PS4 Linux payload lists include firmware 11.50/11.52, but that alone does not prove a particular kernel image works on every PS4 model.
3. **GPU acceleration.** Verify that the chosen PS4 Linux kernel and Mesa build expose the GPU through DRM/GBM and provide EGL/GLES. Do not assume Vulkan is available just because another PS4 model/kernel supports it.
4. **Wayland.** APKLayer requires a Wayland session. If the selected PS4 Linux image only provides X11, add/enable a Wayland compositor or port the shell backend; do not silently claim X11 compatibility.
5. **x86_64 package/runtime.** Build or adapt APKLayer for the PS4's x86_64 userspace. Verify JDK 25, native dependencies, memory limits and ARM64 translation on the console.
6. **Controller and audio.** Map the DualShock 4 through Linux input/evdev to APEX's consistent game-control profile; validate audio through the available Linux sound backend.
7. **Thermals and memory.** Measure sustained game load, temperature, memory use and frame pacing before enabling the full game library.

## Build and test order

- [ ] Identify PS4 model, CUH number and southbridge; choose a matching Linux kernel/image.
- [ ] Boot Linux and verify CPU architecture, RAM, storage, network and temperature.
- [ ] Verify Mesa renderer, DRM device, EGL/GLES and Wayland compositor.
- [ ] Verify PipeWire/GStreamer and DualShock 4 input.
- [ ] Build/install APKLayer x86_64 with JDK 25 and all host dependencies.
- [ ] Run an ordinary small APK, then a 2D game, then Red Ball 4.
- [ ] Validate ARM64-only native libraries through APKLayer's translator.
- [ ] Integrate APEX launcher, APK/XAPK selection, game profiles and controller mapping.
- [ ] Produce a reproducible Linux image/package and document startup/recovery.

## What changes in packaging

The first deliverable should be a **PS4 Linux image or installable Linux package**, not a PS4 `.pkg` containing a pretend PRX. A later Orbis-side helper/launcher may be considered, but it is not required for APK execution while Linux is running.

## Current status

- [x] APKLayer source is pinned as a Git submodule under `translayer/vendor/apklayer`.
- [x] Separate PS4-Linux development branch created.
- [x] Linux-first architecture and test plan documented.
- [ ] PS4 model/southbridge identified.
- [ ] Matching Linux image booted and GPU acceleration verified.
- [ ] APKLayer x86_64 runtime built and launched on the PS4.
- [ ] Red Ball 4 tested.
- [ ] APEX launcher integrated.

No PS4 Linux boot, APK launch, performance or game compatibility is claimed until tested on the actual console.
