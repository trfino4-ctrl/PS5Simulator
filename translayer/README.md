# APEX TransLayer

**A modular Android game compatibility project for jailbroken PlayStation 4.**

> Current status: milestone 0.7.27 adds a bounded DEX object-operation bridge: move-object, new-instance/new-array, array length and element access, plus instance-field and static-field get/set routed through an explicitly bound ART heap. ART session initialization validates the DEX image, and object creation rejects abstract/interface types. These are tested interpreter/heap primitives, not a complete Android ART implementation. The APK boot path still deliberately reports `BLOCKED_ART`, and XAPK split installation still reports `BLOCKED_SPLITS`; Android framework bootstrap, complete verifier/class loading and initialization, exception handling, automatic class initialization, complete DEX field-layout/inheritance semantics, full DEX opcode coverage, JNI transitions, Bionic ABI services, Android Activity startup, Android graphics translation, audio and game compatibility remain incomplete. The PS4 GNM triangle renderer and PKG build are separate graphics/package milestones; real-PS4 rendering and Red Ball 4 execution still require hardware validation.

## Architecture

An APK is not a PS4 executable. Android games may contain ARM64 machine code, expect Android's Bionic/ART/JNI services, and render through Android graphics APIs. A PS4 homebrew app runs as an x86-64 Orbis process and uses the console's own system and graphics interfaces. A useful compatibility system therefore needs independent layers:

1. **Package and metadata** — inspect APK/XAPK archives, manifests, split packages, assets and native ABIs.
2. **CPU compatibility** — decode AArch64 instructions into an explicit intermediate representation (IR), then compile supported IR blocks into native x86-64 code.
3. **ELF and dynamic linking** — inspect ARM64 ELF objects, stage loadable segments, apply relocations, resolve imports and implement Android's linker behavior.
4. **Android API** — progressively implement Bionic, JNI, NativeActivity, assets, threading, file, input and lifecycle contracts.
5. **Graphics, audio and input** — map supported Android rendering/audio/input behavior to PS4 interfaces.
6. **Runtime and launcher** — load, isolate, configure and report compatibility per game.

A game should only be marked compatible after a reproducible test on real hardware.

## Included in milestone 0.7.27 — DEX object operations and ART heap bridge

- Added bounded `move-object`, `new-instance`, `new-array`, `array-length`, `aget`/`aput` and instance `iget`/`iput` opcode handling. Operations use an explicit callback rather than interpreting guest handles as host pointers.
- Added a caller-owned ART heap binding for object and array allocation, narrow/wide array access, instance-field storage, per-class static-field slots and array-length reads. `sget`/`sput` are bridged through the same bounded callback.
- ART sessions now validate and retain DEX header metadata before execution. `new-instance` only accepts a declared concrete class and rejects abstract classes and interfaces.
- Host regression tests cover callback dispatch, array and instance-field access, a complete ART-to-heap `new-instance` call, and rejection of abstract/interface allocation.
- The heap must be bound explicitly by the caller; static and instance field slots are keyed by DEX field index but full field-layout, inheritance, reference typing and resolution semantics are not implemented. Class initialization state can be tracked, but automatic superclass/`<clinit>` execution is not implemented. Verifier, exceptions/try-catch, complete DEX instructions, framework classes, JNI/Bionic transitions and Activity lifecycle integration remain unfinished. APK boot does not yet create/bind this heap or launch application code, so it continues to report `BLOCKED_ART` rather than claiming a launch.

## Included in milestone 0.7.25 — APEX visual shell and APK artwork

- Redesigned the HOME screen, MY GAMES library, BROWSER hub and SETTINGS panels with the dark APEX card layout and purple/teal accents.
- Game cards start with a neutral APK badge; APEX does not invent or download game-cover art.
- APEX checks common launcher PNG names inside an APK (such as `ic_launcher.png`, `app_icon.png`, and `launcher_icon.png`) and displays a 64×64 scaled icon when found.
- APKs using only adaptive-icon XML, vector XML, WebP, or unusual resource names still show the neutral badge; full Android resource-table icon resolution is not included yet.
- The WebKit browser remains a separately launched OrbisWeb companion app; the BROWSER page is its APEX launch and download-routing hub, not an embedded web renderer.

## Included in milestone 0.7.24 — browser handoff

- Added a BROWSER page to the PS4 UI. Pressing X asks System Service to launch the OrbisWeb companion app (title ID `WISP00001`).
- Before launch, APEX creates `/data/apks` and atomically sets OrbisWeb's `download_folder=/data/apks` in `/data/Wisp/settings.txt`, preserving other browser preferences.
- OrbisWeb versions with its download-folder setting (v00.29 and later) therefore save browser downloads to the APK folder. After returning to APEX, the existing periodic scanner discovers completed APK/XAPK files.
- This is a companion-app handoff, not an embedded WebKit view: OrbisWeb must be installed separately, and its WebKit/GLib/Mesa dependencies are not yet bundled into the APEX PKG.
- The browser launch, HTTPS transfers, download routing and scanner handoff still require a real PS4 test, including firmware 11.50.

## Included in milestone 0.7.23

- Added bounded DEX `invoke-virtual`, `invoke-super`, `invoke-direct`, `invoke-static` and `invoke-interface` dispatch in both 35c and range forms.
- Calls are routed through an explicit runtime callback with validated method indexes, argument registers and ordered 32-bit argument words; the interpreter does not fabricate Java method results.
- Added strict immediate `move-result` / `move-result-object` consumption and negative tests for missing dispatchers.
- This is an ART-facing method-dispatch boundary, not a complete ART class/object model, verifier, exception engine, framework bootstrap or application launcher.

## Included in milestone 0.7.22

- Added complete in-memory validation for standard DEX headers, Adler-32 checksums and map-list consistency.
- Added bounded extraction of a selected `classes.dex`, `classes2.dex`, etc. entry from an APK, with ZIP CRC verification and a caller-supplied memory budget.
- Loaded DEX images can now resolve a class descriptor and method name, then pass the resolved method's code item to the integer interpreter.
- Added tests that build a small APK, load its real ZIP entry, resolve a method by name and execute its DEX code, plus checksum and memory-budget failure tests.
- This remains a small DEX execution foundation. It does not yet implement ART's class loader, object model, method invocation, JNI transitions, exception handling, Android framework classes or application lifecycle execution.

## Included in milestone 0.7.21

- Added an isolated, bounded Dalvik/DEX interpreter slice for 32-bit integer moves, constants, arithmetic, shifts, conditional branches and returns.
- Execution uses caller-owned guest registers, validated code-unit bounds, explicit register/branch/division errors, and a hard instruction budget to stop runaway loops.
- Unsupported operations such as invoke, object/array access, exceptions, wide values and floating point fail closed with the opcode recorded for diagnostics.
- Added host tests for arithmetic, moves, signed shifts, branch paths, invalid registers, divide-by-zero, unsupported opcodes and instruction-budget exhaustion.
- This is the first execution-engine slice, not a complete ART runtime and not yet connected to DEX class/method resolution, code_item extraction, JNI invocation, Android framework startup or the APK Boot launch path. APKs must not be reported as launched based on this interpreter test alone.

## Included in milestone 0.7.20

- APK boot preflight now streams every `classes*.dex` entry, validates its standard DEX header and fixed-section bounds, and checks both the enclosing ZIP CRC and DEX Adler-32 checksum.
- The parser accepts standard DEX versions 035 and 037–040. DEX 041's 0x78-byte container header is detected and rejected explicitly instead of being misread as a standard 0x70-byte DEX header.
- This remains a preflight stage, not an ART/DEX interpreter. The boot flow still stops before application bytecode execution.

## Included in milestone 0.7.19

- Added an APK boot session that validates the selected archive, requires a parsed application/activity manifest and initializes the corresponding Android metadata runtime.
- The PS4 Library Analyzer can run this boot preflight with Square and reports separate results for invalid archives, invalid/missing manifest metadata, XAPK split installation and the missing ART/DEX execution backend.
- Valid single APKs currently stop explicitly at the ART/DEX blocker. XAPK split installation is also not implemented. This milestone does not claim that any APK/game has launched.

## Included in milestone 0.7.18

- PT_TLS metadata now retains the ELF alignment skew (`p_vaddr % effective p_align`) as well as the normalized alignment and segment sizes.
- Added a non-zero-skew fixture and a `p_align = 0` normalization test. This captures the information required by AArch64/Bionic TLS layout without claiming that per-thread TLS, TCB/DTV or TLS relocations are implemented.

## Included in milestone 0.7.17

- The AArch64 ELF inspector recognizes one PT_TLS program header and validates its file/memory sizes, alignment, PT_LOAD containment and file-offset correspondence.
- Added a bounded template materializer that copies the relocated p_filesz bytes and zero-fills the remaining p_memsz bytes. Capacity failures report the required size without partially writing the output.
- This is TLS metadata/template support only. Per-thread TLS allocation, TCB/DTV layout, TLS relocations, TLSDESC, __tls_get_addr and Android thread creation remain unimplemented.

## Included in milestone 0.7.16

- Added AArch64 `MRS TPIDR_EL0` and `MSR TPIDR_EL0` decoding and execution in both the checked IR interpreter and x86-64 JIT.
- The guest CPU state now retains its TPIDR_EL0 value, and XZR behavior is covered in interpreter and JIT tests.
- This is only the CPU-register prerequisite for Android thread-local storage. PT_TLS allocation, TLS relocations, `__tls_get_addr`, guest thread creation and per-thread Bionic state are not implemented by this milestone.
- Other system-register instructions remain unsupported and fail closed.

## Included in milestone 0.7.15

- Added bounded execution of `+"`DT_INIT`"+` and `+"`DT_INIT_ARRAY`"+` functions through the existing guest CPU dispatcher.
- Constructors run in dependency-first module order with AArch64 argument registers, an explicit return sentinel, executable-address checks and a per-constructor instruction budget.
- The caller must supply a mapped writable guest stack and register required Bionic/JNI callouts. Unsupported guest calls fail explicitly; this does not provide complete Android startup.

## Included in milestone 0.7.14

- The AArch64 ELF inspector now validates `DT_INIT`, `DT_INIT_ARRAY` and `DT_INIT_ARRAYSZ` metadata, including executable-segment, range and pointer-width checks.
- Added a bounded collector that returns `DT_INIT` first, followed by non-null, relocated init-array guest addresses. It reports required capacity without partially writing the output buffer.
- This stage only discovers constructor addresses. It does not execute constructors; guest-callout shims, TLS, Bionic/JNI services and Android process startup are still required.

## Included in milestone 0.7.13

- Added a pinned OpenGNM-PSBC host submodule and CI steps to generate Mesa/GLSL support headers, compile GLSL to SPIR-V, then compile PS4-base GFX7 vertex and pixel shader binaries.
- Added a real GNM draw path: two render-target views are created over the app's two linear VideoOut buffers; shader metadata and code are loaded from `/app0/assets/shaders`; the GPU command buffer selects the active target, applies viewport/scissor state, binds VS/PS and issues a three-vertex triangle-list draw.
- The GPU completion marker is checked before the caller submits that same framebuffer to VideoOut. GNM renderer memory is released at application shutdown and on partial initialization failure.
- The GPU Lab can initialize the renderer and overlays the triangle into its right-hand panel while retaining the existing UI.
- PKG generation includes both shader binaries; CI validates that both entries exist in the final package.
- Build success proves that the shader binaries, renderer and PKG compile together. It does not prove that the triangle has been visually verified on a physical PS4, and it does not mean Android Vulkan/OpenGL ES calls are translated. The next verification is a hardware test on the target firmware, followed by Android graphics API mapping.

## Included in milestone 0.7.12

- Added OpenGNM as a pinned Git submodule at `translayer/graphics/opengnm`, using its Orbis backend and firmware GNM driver forwarding.
- The PS4 package build now compiles the OpenGNM static library and links it with the TransLayer executable and `libSceGnmDriver`.
- Added a GPU Lab page with an explicit, user-triggered hardware smoke test.
- The smoke test allocates bounded Garlic direct memory, prepares a GNM draw command buffer with default hardware state, emits a zero-count draw and an end-of-pipe marker, submits it with `sceGnmSubmitCommandBuffers`, calls `sceGnmSubmitDone`, then checks the marker with a fixed spin budget.
- Every exit path releases the direct-memory mapping and allocation. The UI reports the exact stage if allocation, mapping, command creation, submission or GPU completion fails.
- This is not a pixel-rendering test: no render target or shader pipeline is created, and no Android Vulkan/OpenGL ES guest calls are translated yet. It is the first hardware-facing GPU command-queue milestone.

## Included in milestone 0.7.11

- Added an end-to-end test that builds a two-library ARM64 ELF dependency set, resolves and stages its native images, maps PT_LOAD segments into sparse guest memory, then starts the guest CPU at a function address inside the loaded root image.
- The guest function executes real AArch64 instructions through the bounded guest CPU dispatcher and JIT, returns through X30, and verifies the expected X0 result and halt address.
- The native-loader host test now links the same guest CPU/JIT implementation used by the standalone CPU tests, so loader-to-memory-to-CPU integration is exercised in CI.
- This is a controlled native-code execution fixture, not an Android app launch: NativeActivity startup, Bionic/JNI ABI trampolines, Android services, graphics/audio and complete title compatibility remain pending.

## Included in milestone 0.6.9

- Added a bounded registry for up to 32 already-loaded AArch64 ELF modules, keyed by unique SONAME.
- The resolver searches validated dynamic symbol tables and returns guest addresses computed from each module's load bias.
- Only defined global/weak symbols with default/protected visibility and NOTYPE/OBJECT/FUNC type are eligible.
- Duplicate SONAMEs, unvalidated/unloaded modules, invalid symbol records and address overflow are rejected.
- Versioned imports deliberately fail closed: provider DT_VERDEF parsing is not implemented yet.
- The registry borrows the original ELF byte buffers; callers must keep them alive while registered.
- This is symbol-scope infrastructure only. It does not discover/load DT_NEEDED files, map guest memory, run constructors, or provide ARM64-to-host call trampolines.

## Included in milestone 0.6.8

- PS4 Library entries now retain the parsed `ApexManifestInfo` returned by APK/XAPK analysis.
- Changing the selected package refreshes a per-selection Android runtime session from its validated manifest metadata.
- Library and Analyzer pages show the decoded package ID and whether runtime metadata is configured.
- Missing or invalid manifests leave the session unconfigured; switching selection resets the prior metadata session.
- The UI labels this as metadata/session configuration only. It does not claim to load native libraries, execute DEX/ART or launch the Android application.

## Included in milestone 0.6.7

- Runtime sessions can now initialize directly from the validated `ApexManifestInfo` returned by APK/XAPK package inspection.
- The byte-buffer manifest initializer delegates to the same metadata path, avoiding duplicate initialization rules.
- SDK defaults remain minSdk 1 and targetSdk=minSdk when declarations are absent.
- Manifest metadata is copied into the runtime session; callers may pass the session's own manifest pointer safely.
- Tests cover package identity, version/activity metadata, SDK defaults, invalid package metadata, and null arguments.
- This connects package metadata to the runtime coordinator; it does not yet load Android native libraries, execute DEX/ART, or launch NativeActivity.

## Included in milestone 0.6.6

- APK and XAPK split inspection extracts the root `AndroidManifest.xml` member from stored or DEFLATE ZIP entries.
- ZIP local/central metadata, size bounds, optional data descriptors and CRC32 are verified before manifest parsing.
- Manifest decompression uses bounded 4 MiB uncompressed / 8 MiB compressed limits.
- Parsed package name, version code, SDK levels, application/activity metadata and NativeActivity declaration are exposed in `ApexPackageInfo`.
- XAPK manifest parsing runs on the staged nested split and retains the first successfully parsed manifest; malformed split manifests do not poison other split inventory.
- Host integration fixtures cover standalone compressed APK manifest parsing and a DEFLATE-compressed XAPK split containing a compressed manifest.
- `resources.arsc` references, split-manifest merging and launch-activity/intent resolution remain unsupported.

## Included in milestone 0.6.5

- Compressed XAPK nested APK split inventory through streaming ZIP/DEFLATE reads.
- Nested split staging uses a bounded 32 KiB transfer buffer and a 512 MiB uncompressed-size cap.
- CRC-invalid, encrypted, unsupported-codec, oversized, Zip64 and multi-disk nested APKs are skipped and never inventoried.
- Stored and DEFLATE XAPK split tests cover successful inventory and corrupted CRC rollback.

## Included in milestone 0.6.4

- APK-backed Android asset manager mode; `AAsset` facade can open assets directly from APK ZIP members.
- Both stored and raw-DEFLATE entries use the streaming ZIP reader, with fixed-size input buffers, validated sizes and CRC32.
- AAsset-style read, length, remaining-length, seek and lazy `getBuffer` work through archive-backed handles.
- Random seek reopens and replays the member to the requested uncompressed offset; it avoids storing the full decompressed member unless `getBuffer` is explicitly requested.
- Directory-backed asset mode remains available and keeps its no-follow path traversal protections.
- Tests cover stored/DEFLATE APK assets, cursor-preserving `getBuffer`, backward seeks, handle lifetime after manager reset and CRC failure.
- This is still a namespaced host facade; it does not export Android's native `AAssetManager` ABI or install guest AArch64 symbol trampolines.

## Included in milestone 0.6.3

- Bounded streaming ZIP/APK member reader for stored entries and raw DEFLATE entries.
- Validates EOCD and central/local header ranges, local/central name and method/flag consistency, ZIP32 sizes, and optional signed data descriptors.
- Rejects unsafe paths, duplicate matching entries, encrypted entries, unsupported compression methods, Zip64, multi-disk archives and files outside the ZIP32 limit.
- Reads in fixed-size chunks without allocating the full uncompressed member; validates uncompressed length and CRC32 at end-of-stream.
- Host fixtures cover stored/DEFLATE data, small chunked reads, signed data descriptors, CRC mismatch and traversal/backslash path rejection.
- This ZIP module remains separate from the extracted-directory AAsset facade and XAPK nested-APK scanner; those integrations are not complete yet.

## Included in milestone 0.6.2

- Namespaced Bionic `liblog` adapters for write, printf-style print, va_list print and loggability checks.
- Uses the existing bounded per-session logger and host sink, preserving priority filtering and truncation behavior.
- Host tests cover formatted output, priority routing, filtering, invalid arguments and sink counts.
- This is not an exported `liblog.so` ABI; guest AArch64 symbol mapping and call trampolines remain pending.

## Included in milestone 0.6.1

- Namespaced Bionic system-property compatibility wrappers over the per-session property store.
- Supports `__system_property_get`-style lookup, `find`, `read`, read-callback and serial access semantics.
- Tests cover missing properties, value lengths, property updates/serial changes, callbacks and invalid arguments.
- This module does not export the actual Bionic symbol names from a guest ELF and does not provide ARM64-to-host ABI trampolines or concurrent property waiting.

## Included in milestone 0.6.0

- Namespaced host-side AAsset compatibility facade over the symlink-safe extracted asset reader.
- Supports Android NDK access-mode values (UNKNOWN, RANDOM, STREAMING and BUFFER), read/EOF/error semantics, 64-bit seek, total and remaining length, lazy whole-buffer access and close.
- `getBuffer` preserves the caller's current file position; reads remain streaming unless whole-buffer access is explicitly requested.
- Host tests cover sequential/random-style access, mode validation, buffer access, cursor preservation, EOF and invalid arguments.
- This is not yet the exported `libandroid.so` ABI: guest AArch64 symbol stubs/trampolines, directory enumeration, file-descriptor APIs and the new 0.6.3 ZIP reader is separate; ZIP-backed AAsset integration remains pending.

## Included in milestone 0.5.11

- Asset I/O now uses POSIX file descriptors throughout, avoiding stdio `fdopen` support differences in the OpenOrbis libc.
- Seek offsets are range-checked before changing the underlying descriptor position, so rejected seeks do not corrupt the caller's current asset cursor.
- Host regression tests verify the cursor remains unchanged after out-of-range seeks.
- The previous Android asset root protections remain: no-follow checks on every path component and regular-file-only access.

## Included in milestone 0.5.10

- Android asset file access now walks each path component relative to an open directory descriptor and applies no-follow semantics to every component.
- Rejects symbolic links in both intermediate directories and final asset files, preventing traversal outside the configured asset root.
- Opens only regular files and uses nonblocking open before type validation to avoid hanging on FIFO/device entries.
- Host tests cover final-file and intermediate-directory symlink escape attempts in addition to normal streaming reads, seeking, EOF, invalid paths and handle state.
- Asset roots must still be populated by a trusted extraction step; this check protects runtime reads but does not replace safe archive extraction.
- The asset manager now supports either a validated extracted directory or a single APK archive. Its namespaced AAsset behavior facade can stream stored and DEFLATE entries, seek by replaying the compressed member and lazily materialize a full buffer when explicitly requested. It still does not export Android's native AAssetManager ABI or guest AArch64 trampolines; XAPK nested-split assets are not yet connected to this manager.

## Included in milestone 0.5.8

- Per-session Android logging wrapper with Android-compatible priority values (VERBOSE through FATAL; SILENT disables output).
- Supports raw message writes and printf-style formatting through a host-provided sink callback.
- Applies minimum-priority filtering, bounds tag/message buffers, marks truncated records, and tracks emitted/dropped messages.
- Host tests cover priorities, formatting, filtering, truncation, missing sink and invalid arguments.
- This is an internal logging layer, not yet exported as Bionic `__android_log_write` / `__android_log_print` symbols. Log transport to the PS4 UI/file/network still needs a concrete sink.

## Included in milestone 0.5.7

- Bounded per-session Android system-property store with a 96-entry capacity.
- Provides validated set/get/find/read/read-callback operations, bounded property names and values, and monotonically updated serials.
- Runtime sessions now carry their own property store; it is reset with the session.
- The store does not invent Android device identity values. A future target profile must seed truthful, internally consistent platform properties before exposing Bionic symbols.
- Access is caller-serialized until the Android runtime threading/locking layer is implemented.

## Included in milestone 0.5.6

- Android runtime sessions can now be initialized directly from parsed AXML manifest bytes.
- Package name, declared SDK values, version code and activity metadata are retained in the per-game session.
- Android's documented manifest defaults are applied when SDK declarations are absent: minSdkVersion defaults to 1 and targetSdkVersion defaults to minSdkVersion.
- Integration tests cover manifest-to-runtime setup, NativeActivity metadata propagation, SDK defaults and malformed-input rejection.
- APK ZIP extraction, split-manifest merging and resource-table resolution remain pending; callers must currently supply the decoded manifest member bytes.

## Included in milestone 0.5.5

- Bounded Android compiled binary XML (AXML) manifest parser.
- UTF-8 and UTF-16 string-pool decoding with bounds checks and UTF-16 surrogate handling.
- Extracts package name, versionCode, minSdkVersion, targetSdkVersion, application/activity presence and NativeActivity declarations.
- Validates XML chunk boundaries, string indices, attribute table sizes, element nesting and required manifest package metadata.
- Host-side synthetic AXML fixtures test metadata extraction and malformed/truncated input rejection.
- It parses a supplied manifest buffer only; APK ZIP-member extraction, resource-table reference resolution, split-manifest merging and launch-intent selection remain future work.

## Included in milestone 0.5.4

- Per-game Android runtime session object with package name, min SDK and target SDK metadata.
- Explicit native-library loading states and a guarded activity lifecycle state machine.
- JNI native registration is accepted during the native-load phase and exact lookup remains available after successful load.
- Invalid lifecycle transitions and failed native loads enter explicit error states; host tests cover normal resume/pause/stop/restart and failure paths.
- This remains a runtime coordinator only. It does not execute DEX/ART bytecode, provide a complete JNIEnv, implement Bionic syscalls or launch NativeActivity callbacks.

## Included in milestone 0.5.3

- Bounded JNI native-registration registry for guest class/name/signature mappings.
- JNI method-descriptor validation, duplicate detection, atomic batch registration, address replacement and exact lookup.
- Registry stores AArch64 guest virtual addresses and never treats them as host function pointers.
- Host-side tests cover valid registration, lookups, replacement, invalid descriptors, atomic failure, capacity limits and reset.
- This is registry infrastructure only: JNI invocation, JNIEnv/JNINativeInterface tables, Java VM, class loading, references and guest-to-host call trampolines are not implemented.

## Included in milestone 0.5.1 (foundation)

- Versioned GTA V-style DualShock 4 control profile with on-foot, vehicle, menu and combat contexts.
- Context-aware mapping of face buttons, shoulders, triggers, sticks, D-pad and Options into game actions.
- Profile validation rejects duplicate physical buttons, duplicate action bits, unknown input/action bits, invalid counts, and missing navigation or context-required actions.
- Analog stick vectors are preserved and also raise explicit MOVE/LOOK activity action flags.
- Host-side control mapping tests are included in the CI test target.
- The profile engine is a reusable input layer; it is not yet connected to a live Android game session or per-game touch-layout extraction.

## Included from milestone 0.4.0

- Native 1080p PS4 interface using SceVideoOut framebuffer presentation.
- DualShock 4 input using SceUserService and ScePad.
- Five pages: Overview, Library, Analyzer, Settings and CPU Lab.
- APK/XAPK scanning from /data/TransLayer/imports, /mnt/usb0 and /mnt/usb1.
- Streaming ZIP inspection of XAPK containers and stored/DEFLATE nested APK splits (bounded temporary-file staging).
- Per-split manifest, DEX, ARM64/ARMv7/x86-64 library, asset and packed-asset inventory.
- Explicit skipped-split reporting for compressed or encrypted nested APK members.
- GNU-hash dynamic symbol-table parsing and versioned DT_VERSYM / DT_VERNEED imports.
- A resolved staging API for AArch64 ABS64, GLOB_DAT and JUMP_SLOT using a guest-address resolver callback.
- Standard DT_RELR and Android DT_ANDROID_RELR direct/bitmap relocation parsing and application.
- AArch64 decoder that emits a bounded, explicit IR block.
- IR execution with 31 guest general-purpose registers, SP, PC and width-aware W/X register behavior.
- Native x86-64 code emitter for the currently supported IR operations: NOP, MOVZ/MOVK, ADD/SUB immediate, AND/ORR/EOR, LDR/STR, B/BL and RET.
- Guest-memory address-range checks emitted into native load/store code.
- A per-block JIT object with explicit allocation, sealing and release callbacks.
- W^X memory lifecycle: allocate writable memory, then seal it read/execute before calling generated code. The implementation never requests a writable-and-executable mapping.
- ELF64 little-endian AArch64 ET_DYN/ET_EXEC header and program-header validation.
- Bounded PT_LOAD staging into a caller-owned guest image buffer, including zero-filled BSS tails.
- DT_SONAME and DT_NEEDED extraction with bounded dependency-name storage.
- R_AARCH64_RELATIVE RELA plus standard/Android RELR direct and bitmap relocation with overflow and target-range checks.
- Dynamic symbol inventory using DT_HASH / DT_GNU_HASH, including symbols, bindings, types and versioned DT_VERNEED dependencies.
- Resolved staging for ABS64, GLOB_DAT and JUMP_SLOT; unresolved strong imports fail before the destination is changed.
- REL, Android APS2 packed REL/RELA and text relocations remain explicitly rejected.
- CPU Lab identifies the ELF stager and its current limitations.
- Host-side unit tests for the AArch64 decoder/IR executor, native x86-64 JIT execution, ELF bounds, metadata, relative relocations and nested APK/XAPK scanning.
- GitHub Actions runs all three host test suites before the PS4 PKG build.

## AArch64 instruction coverage

The tested subset contains 49 IR operations across the following instruction families:

| AArch64 instruction family | Behavior |
|---|---|
| NOP | No operation |
| MOVZ / MOVK / MOVN | Move wide immediate |
| ADR / ADRP | PC-relative address generation |
| ADD / SUB immediate and shifted register | 32-bit and 64-bit forms, including flag-setting forms |
| ADC / SBC | Carry-aware add/subtract, including flag-setting 32-bit and 64-bit forms |
| MADD / MSUB | 32-bit and 64-bit multiply-accumulate/subtract, including MUL/MNEG aliases |
| LSLV / LSRV / ASRV / RORV | 32-bit and 64-bit variable shifts and rotations, with counts reduced modulo width |
| CSEL / CSINC / CSINV / CSNEG | NZCV-controlled register selection, increment, inversion and negation |
| AND / ORR / EOR shifted register | LSL and LSR operand shifts |
| AND / ORR / EOR / ANDS immediate | Expanded bitmask-immediate forms |
| SBFM / BFM / UBFM | Sign/bitfield/unsigned bitfield operations and common aliases |
| LDR / STR | Integer unsigned, unscaled, pre/post-index and register-offset accesses |
| LDRSB / LDRSH / LDRSW | Sign-extending narrow and literal loads |
| LDP / STP | Integer register pairs with offset, pre-index and post-index addressing |
| B / BL / BR / BLR / RET | Direct and register-indirect control flow |
| B.cond / CBZ / CBNZ / TBZ / TBNZ | Conditional, zero and bit-test branches |

Unsupported instructions such as atomic operations, SIMD/FP, divide, conditional compare/select, exceptions and system instructions are not silently approximated. Translation stops and reports the guest PC plus the raw opcode. The JIT similarly rejects IR operations or encodings outside its declared subset.

## Android ELF scope

The ELF code is a deliberately bounded first loader stage, not a general Android dynamic linker. It accepts ELF64 little-endian AArch64 ET_DYN/ET_EXEC files, validates the ELF and program-header ranges, and stages non-overlapping PT_LOAD segments into a buffer supplied by the caller.

The basic staging API applies R_AARCH64_RELATIVE and standard/Android RELR. The resolved staging API additionally supports ABS64, GLOB_DAT and JUMP_SLOT through a caller-supplied guest-address resolver. GNU-hash symbol counts, dynamic symbols, and VERSYM/VERNEED import versions are inspected with bounded reads. This is not a complete Android dynamic linker: it does not yet locate or load DT_NEEDED dependencies, provide Android system libraries, implement TLS, run constructors, implement Bionic/JNI, or transfer control to guest code. REL, Android APS2 packed REL/RELA and text relocations remain unsupported.

Many Android shared libraries depend on symbol-based relocations and Android linker-specific behavior. Therefore a library that passes this ELF inspection is **not** yet guaranteed to load or run in an Android game.

## Running host tests

From the translayer directory on an x86-64 Linux system with a C11 compiler:

~~~sh
make test
~~~

This runs:
- AArch64 decoder and IR interpreter tests.
- Native x86-64 JIT tests that allocate RW code memory, seal it RX, execute generated code and test memory-range failures.
- Android ELF tests include malformed ranges, GNU hash, dynamic symbol versions, resolver callbacks, RELA, standard/Android RELR and unsupported relocation rejection.

The normal make pkg target remains the PS4 package build. Host ZIP/AAsset, compressed XAPK and APK-manifest integration tests require the runner's zlib development package; the workflow installs it and fetches the pinned OpenOrbis `zlib_partial` source for the PS4 build. The upstream zlib license notices remain in that source distribution.

## PS4 runtime check

Install the PKG and open **CPU Lab**. Press X to run the native JIT self-test. A passing result means the console accepted the memory-protection transition and the generated arithmetic block returned the expected values. A failure is displayed with its result code.

The host CI proves the generated code and ELF parser on the GitHub Linux runner and builds the PS4 package. It cannot run the PKG on physical PS4 hardware; the CPU Lab check is the on-console validation step.

## Controller map

| DualShock 4 | Action |
|---|---|
| D-pad Left / Right | Previous / next page |
| L1 / R1 | Previous / next page |
| D-pad Up / Down | Select package in Library |
| Cross (X) | Open Library or selected package; run the CPU Lab self-test |
| Circle (O) | Return to Overview |
| Triangle / Options | Rescan APK/XAPK storage |

## Package import

Copy .apk or .xapk files to **/data/TransLayer/APKs/** (the primary library folder). Files in subfolders up to three levels deep are indexed too. The older /data/TransLayer/imports folder remains supported for backward compatibility. APK/XAPK files in the root of a USB drive mounted as /mnt/usb0 or /mnt/usb1 are also indexed. Open TransLayer and press Triangle to rescan.

The package indexer streams ZIP central-directory metadata without loading an entire XAPK into memory. XAPK nested APK splits can use stored (method 0) or DEFLATE (method 8) compression; compressed splits are streamed through the ZIP reader into a temporary file (32 KiB transfer buffer, 512 MiB uncompressed-size cap) before inventory. The scanner also extracts and parses root `AndroidManifest.xml` entries from standalone APKs and nested XAPK splits, verifying ZIP headers, descriptors, size bounds and CRC. Manifest parsing is limited to 4 MiB uncompressed / 8 MiB compressed; `resources.arsc` references, split-manifest merging and launch-intent selection remain unsupported. The APK-backed AAsset manager separately reads stored/DEFLATE assets from a single APK. The native-library staging module can enumerate APK ZIP entries and stream `lib/arm64-v8a/*.so` entries into a caller-owned directory with CRC verification, output-name/path checks and ELF64 little-endian AArch64 header validation. Non-ARM64 ABIs are counted but not extracted; the current extractor handles a standalone APK, not XAPK nested splits. This is only file staging and ELF preflight. A separate dependency planner now scans the staged directory, maps `DT_NEEDED` names to `DT_SONAME` providers, builds the reachable dependency closure, reports missing providers (including Android system libraries not yet implemented), and records a dependency-first mapping plan while tolerating dependency cycles. The native loader now builds a bounded in-memory guest image map for the reachable local modules, assigns non-overlapping synthetic guest address ranges, registers all modules in one SONAME/symbol scope, and only then applies the ELF loader's supported RELA relocations (including versioned imports resolved between bundled modules). The AArch64 interpreter can now access discontiguous guest regions through permission-checked read/write callbacks, and JIT execution falls back to the checked IR interpreter for callback-backed sparse memory. The ELF load-map API now maps each PT_LOAD segment into this sparse address space and preserves the segment's R/W/X permissions. AArch64 LDR/STR operations can read/write the relocated image through the same address-space callbacks. This provides a bounded CPU-to-guest-memory bridge without making sparse guest virtual addresses look like one huge contiguous host allocation. A bounded AArch64 guest dispatcher now fetches executable guest bytes, decodes blocks, caches IR by guest PC and code-generation, executes register/control-flow-only blocks with the x86-64 JIT, and routes memory-bearing blocks through the permission-checked sparse-memory interpreter. Instruction budgets and an optional stop PC bound execution; unsupported instructions fail explicitly. This is a CPU execution loop for the currently supported instruction subset, not yet Android process startup. A bounded guest-address callout table now lets an external native address invoke a registered host callback and return through the guest link register, forming the dispatch boundary for future Bionic/JNI/Android API shims. Callouts must currently be registered explicitly; virtual SONAME providers can satisfy `DT_NEEDED` and their versioned symbol imports resolve to the registered guest trampoline address, but Android system-library exports are not yet auto-populated and the APK load-map planner now accepts the provider registry, treats externally provided SONAMEs as satisfied dependencies, copies external loaded modules and virtual exports into the app's shared symbol scope, and resolves relocations to their guest callout addresses. Actual libc/liblog/JNI shim implementations and automatic registration are still pending. ART, full JNI/Bionic services, constructor ordering, Android lifecycle and graphics/audio integration are still required. Missing Android system libraries remain explicit blockers. Split APK assets are not yet merged into a unified runtime asset namespace. The ELF parser remains a bounded metadata inspector and PT_LOAD stager, not an Android dynamic linker.

## Build

The GitHub Actions workflow is .github/workflows/translayer-build.yml.

Pushes to translayer-foundation run the host decoder/interpreter/JIT/ELF tests, compile the OpenOrbis homebrew, create the PKG and validate package entries. The PKG is uploaded as the APEX-TransLayer-PS4-PKG workflow artifact.

Package version: **0.7.23**

Content ID: **IV0000-APTL00001_00-APEXTRANS0000000.pkg**

## Compatibility roadmap

| Milestone | Work | Status |
|---|---|---|
| 0.1 | PS4 UI, DS4 navigation, APK/XAPK inventory | Added |
| 0.2 | AArch64 decoder, bounded IR and IR interpreter | Added |
| 0.3 | Native x86-64 block emitter and W^X memory lifecycle | Added; physical-console self-test available in CPU Lab |
| 0.4 | ARM64 ELF inspection, PT_LOAD staging and relative RELA | Added; bounded subset only |
| 0.5 | GTA V-style control profile foundation; Android Bionic/JNI and full dynamic linking remain in progress | Control foundation added; runtime pending |
| 0.5.1 | Stored nested XAPK split inventory and ELF relocation type diagnostics | Added; APK execution still pending |
| 0.5.2 | GNU-hash symbols, versioned imports, resolver callback and Android/standard RELR | Added; Android system libraries and runtime still pending |
| 0.5.3 | JNI native-registration registry and descriptor validation | Registry foundation added; JNI invocation and VM remain pending |
| 0.5.4 | Android runtime session and lifecycle coordinator integrated with JNI registry | Coordinator added; Android API execution and ART remain pending |
| 0.5.5 | Bounded AXML manifest metadata parser | Parser added; extracting manifest bytes from APK and resource resolution remain pending |
| 0.6.0 | NDK AAsset behavior facade | Added; extracted-directory backing only |
| 0.6.1 | Bionic system-property wrappers | Added; guest symbol trampolines pending |
| 0.6.2 | Bionic liblog wrappers | Added; guest symbol trampolines pending |
| 0.6.3 | Stored/DEFLATE streaming ZIP/APK member reader | Added |
| 0.6.4 | APK-backed AAsset manager with seek and buffer support | Added; guest ABI integration pending |
| 0.6.5 | Compressed XAPK nested APK split inventory | Added |
| 0.6.6 | APK/XAPK AndroidManifest.xml extraction and AXML metadata parsing | Added; resource resolution and split-manifest merging pending |
| 0.6.7 | Initialize Android runtime directly from parsed package metadata | Added; guest ABI and native app launch pending |
| 0.6.8 | PS4 Library selection feeds validated manifest metadata into runtime session | Added; native loading and app launch pending |
| 0.6.9 | Bounded loaded-module ELF symbol registry and guest-address resolver | Added; dependency loading and version definitions pending |
| 0.7.0 | Dedicated APKs library folder, bounded subfolder scan and symlink-safe import indexing | Added; Android app execution remains pending |
| 0.7.1 | APK central-directory enumeration and streaming ARM64 native-library extraction with ELF header preflight | Added for standalone APKs; runtime mapping, dependency resolution and execution pending |
| 0.7.2 | ZIP enumeration edge-case fixes for ordinary directory entries and NUL-terminated entry names | Added |
| 0.7.3 | Transitive ARM64 ELF DT_NEEDED dependency discovery, SONAME matching and dependency-first mapping plan | Added |
| 0.7.4 | Shared guest-address map for APK native ELF modules, complete symbol scope and supported cross-module RELA relocation application | Added as in-memory guest-image staging |
| 0.7.5 | Sparse guest virtual address regions, permission-checked AArch64 memory callbacks and JIT interpreter fallback | Added |
| 0.7.6 | Map each loaded ELF PT_LOAD segment into sparse guest memory using its R/W/X flags; exercise translated LDR/STR on loaded images | Added |
| 0.7.7 | Bounded AArch64 guest fetch/decode/execute loop, generation-aware block cache, JIT for register-only blocks and checked interpreter for memory blocks | Added for supported instruction subset |
| 0.7.8 | Guest native-callout registry for BL/BLR/PLT targets, host callback dispatch, LR-based return and explicit callback failure | Added as a generic bridge |
| 0.7.9 | Virtual SONAME providers and version-aware native symbol resolution to registered guest callout addresses; virtual providers satisfy DT_NEEDED checks | Added as linker infrastructure |
| 0.7.10 | Multi-module ELF load-map, supported cross-module relocations, PT_LOAD guest mapping and bounded guest CPU dispatcher | Added for supported AArch64 subset |
| 0.7.11 | End-to-end staged ELF → guest memory → AArch64 CPU/JIT execution test | Added; Android application bootstrap remains pending |
| 0.7.14 | Validate DT_INIT/DT_INIT_ARRAY metadata and collect constructor guest addresses | Added |
| 0.7.15 | Execute native constructors through bounded guest CPU in dependency-first order | Added; Bionic/JNI and Android startup remain pending |
| 0.7 | Graphics capability probe and constrained GLES/Vulkan path | Planned |
| 0.7 | Audio, storage, lifecycle and per-game profiles | Planned |
| 0.8 | Game-by-game compatibility tests and performance profiling | Planned |

## Important technical constraints

- The PS4 CPU is x86-64; an ARM64 Android native library cannot be executed as-is.
- **This release does not provide complete ARM64 coverage, a full Android dynamic linker, Bionic/JNI runtime or Android emulator.**
- The current JIT is a per-block compiler. A persistent block cache, invalidation, symbol resolution, TLS, constructor execution and Android runtime integration are future work.
- Instruction translation and ELF staging alone are insufficient: Android dynamic linking, Bionic/JNI, threading, memory behavior, graphics, audio and lifecycle must also be handled.
- OpenOrbis is a homebrew toolchain, not a ready-made Android/Vulkan compatibility runtime.
- The project targets user-provided APK/XAPK files. It does not ship Android games, firmware, proprietary Sony SDK files or copyrighted game data.
- Compatibility and performance vary by title. No compatibility claim should be made until the title reaches a reproducible test on real PS4 hardware.

## Project structure

- translayer/src/main.c — PS4 UI, DS4 control loop, package analyzer and selected-package runtime metadata session.
- translayer/src/a64_translate.c — AArch64 decoder and IR execution engine.
- translayer/src/a64_jit.c — x86-64 code emitter and JIT block lifecycle.
- translayer/src/a64_jit_memory.c — native RW-to-RX executable-memory provider.
- translayer/src/android_elf.c — bounded AArch64 ELF64 inspector, RELA/RELR stager, symbol relocation resolver and DT_INIT/DT_INIT_ARRAY metadata collector.
- translayer/src/android_linker.c — bounded loaded-module symbol registry and guest-address resolver.
- translayer/include/android_linker.h — loaded-module registry and resolver API.
- translayer/tests/test_android_linker.c — module registration, symbol lookup and fail-closed tests.
- translayer/src/android_package.c — streaming APK/XAPK inventory, compressed nested split staging and bounded AndroidManifest.xml extraction/AXML parsing (512 MiB split, 4 MiB manifest caps).\n- translayer/src/android_native_libs.c — standalone APK `lib/arm64-v8a/*.so` streaming extraction, CRC verification and bounded ELF header preflight.\n- translayer/include/android_native_libs.h — native-library staging report and extraction API.\n- translayer/tests/test_android_native_libs.c — valid/invalid ELF, ABI filtering, output collision and symlink-destination tests.
- translayer/src/android_zip.c — bounded ZIP32 stored/DEFLATE member reader with CRC and data-descriptor checks.
- translayer/include/android_zip.h — archive and entry streaming API.
- translayer/tests/test_android_zip.c — stored/DEFLATE, descriptors, CRC and path-validation fixtures.
- translayer/src/android_jni.c — bounded JNI native-method registry.
- translayer/src/android_runtime.c — per-game Android session and lifecycle coordinator, including initialization from parsed package metadata.
- translayer/include/android_runtime.h — runtime configuration, parsed-manifest initialization, JNI integration and lifecycle API.
- translayer/tests/test_android_runtime.c — runtime state-transition and JNI integration tests.
- translayer/src/android_properties.c — bounded Android system-property storage and read API.
- translayer/include/android_properties.h — Android property store and read interfaces.
- translayer/tests/test_android_properties.c — property validation, capacity and read tests.
- translayer/src/android_log.c — bounded Android-compatible priority/filter/format logging.
- translayer/include/android_log.h — logging records, sink and session API.
- translayer/tests/test_android_log.c — priority, formatting, truncation and sink tests.
- translayer/src/android_assets.c — directory-backed and APK ZIP-backed Android asset manager.
- translayer/tests/test_android_aasset_zip.c — stored/DEFLATE archive-backed AAsset behavior, seek, buffer and CRC tests.
- translayer/include/android_assets.h — Android asset manager and file-handle API.
- translayer/tests/test_android_assets.c — path validation, read, seek and handle tests.
- translayer/src/android_aasset_compat.c — namespaced NDK AAsset behavior facade.
- translayer/include/android_aasset_compat.h — asset access modes and read/seek/buffer interface.
- translayer/tests/test_android_aasset_compat.c — NDK-style AAsset compatibility tests.
- translayer/src/bionic_properties_compat.c — namespaced Bionic property API wrappers.
- translayer/include/bionic_properties_compat.h — Bionic property compatibility declarations.
- translayer/tests/test_bionic_properties_compat.c — system-property API behavior tests.
- translayer/src/bionic_log_compat.c — namespaced Bionic liblog adapters.
- translayer/include/bionic_log_compat.h — liblog wrapper declarations.
- translayer/tests/test_bionic_log_compat.c — Bionic log wrapper tests.
- translayer/src/android_manifest.c — bounded compiled Android XML manifest parser.
- translayer/include/android_manifest.h — manifest metadata structures and parser API.
- translayer/tests/test_android_manifest.c — AXML metadata, malformed-input and runtime integration tests.
- translayer/include/android_jni.h — JNI registration data structures and API.
- translayer/tests/test_android_jni.c — JNI registry and descriptor validation tests.
- translayer/include/a64_translate.h — guest state, IR and memory interface.
- translayer/include/a64_jit.h — JIT interface and memory-provider contract.
- translayer/include/android_elf.h — ELF inspection and staging API.
- translayer/include/android_package.h — package inventory API.
- translayer/tests/test_a64_translate.c — decoder/interpreter tests.
- translayer/tests/test_a64_jit.c — native code-generation and execution tests.
- translayer/tests/test_android_elf.c — ELF parser and relocation tests.
- translayer/tools/make_icon.py — deterministic PKG icon generator.
- translayer/Makefile — OpenOrbis package rules and host test targets.


## Upstream integration

The candidate ART and Vulkan backends, pinned source revisions, license checks and PS4-specific porting gates are documented in [UPSTREAM_INTEGRATION.md](UPSTREAM_INTEGRATION.md). These are evaluated candidates, not yet linked runtime components.

## Third-party code

OpenGNM is included as a pinned MIT-licensed Git submodule; its upstream license remains in `graphics/opengnm/LICENSE`.

The PS4 DEFLATE implementation links the OpenOrbis `zlib_partial` source snapshot pinned in the build workflow. Its upstream zlib copyright and license notices are preserved in that source distribution.
