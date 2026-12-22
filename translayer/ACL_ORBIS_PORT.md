# ACL ART integration on PS4 Orbis

## Current boundary

ACL is a useful reference for the managed-runtime architecture: it starts AOSP
ART through `JNI_CreateJavaVM`, supplies boot class-path jars, and translates
ARM64 native libraries for an x86-64 host. Its current application is an
x86-64 Linux/Wayland process. Its build also expects Linux host ART artifacts,
Linux system libraries, and Linux process facilities. Those binaries cannot be
dropped into an OpenOrbis/Orbis PKG and treated as a PS4 runtime.

The APEX TransLayer build targets `x86_64-pc-freebsd12-elf` and links the
OpenOrbis `libkernel` and PS4 system libraries. The boundary therefore has to
be a separately ported Orbis runtime provider, not ACL's Linux executable or
Linux `libart.so`.

## Pinned ACL source dependency

The upstream ACL repository is now pinned as a Git submodule at
`translayer/vendor/Android-Compatibility-Layer`, commit
`989ed8fcba65986ac2011b2124fda720148c2a49`. GitHub Actions checks out
submodules recursively, so the complete upstream source, its MIT LICENSE, and
NOTICE are available in the build workspace. The pin makes the source
reproducible and avoids copying a partial or license-stripped snapshot.

This is source reuse, not a claim that the Linux ACL executable or its
`libart.so` has become an Orbis PRX. The upstream C++ ART host and Linux
platform dependencies still need a separate Orbis port before they can be
linked into the provider module.

## First integration milestone

APEX now has a versioned C ABI for an Orbis ART provider PRX:

- module path: `/app0/sce_module/libapex_art.prx`
- exported symbols: `apex_art_backend_abi_version`,
  `apex_art_backend_start`, and `apex_art_backend_stop`
- ABI version: `1`
- launch request: validated APK path, package name, main activity, and SDK levels

The Orbis loader uses OpenOrbis' `sceKernelLoadStartModule` and
`sceKernelDlsym` APIs. The PKG rule includes any PRX files placed in
`sce_module/`. The normal host test build refuses to report an ART runtime as
available.

## What this does not claim

There is not yet an Orbis-built ART provider PRX. Therefore the current PKG
still cannot execute DEX bytecode and will remain blocked at the ART stage.
The adapter is an integration point, not the engine itself. A future provider
must actually port/build AOSP ART and its boot image/class path for Orbis,
adapt the required Bionic and kernel interfaces, connect the JNI/native bridge,
and pass runtime tests on a PS4. ACL's Android framework layer and Linux
Wayland/audio backends also need Orbis-specific replacements.

## ACL licensing

ACL's own source is MIT licensed (copyright Reveny, 2026). Its NOTICE states
that the ART and boot-class-path material originates from AOSP under Apache
License 2.0, while LLVM and bundled libraries retain their own licenses.
APEX has not copied ACL source files into this milestone; any later vendoring
must retain the relevant source headers, LICENSE, NOTICE, and third-party
license texts.
