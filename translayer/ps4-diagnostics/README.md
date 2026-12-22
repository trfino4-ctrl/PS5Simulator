# APEX PS4 Southbridge Detector

This is a read-only PS4 userland diagnostic payload. It reads
`hw.sce_subsys_subid` through `sysctlbyname` resolved from `libkernel.sprx`
using the documented-in-project dynlib syscall technique. It does not write
kernel memory, patch firmware, use kernel offsets, or install a kernel.

Build on Linux with GCC and GNU binutils:

```sh
make
```

The output is `which-southbridge.bin`, a raw x86-64 payload for Payload Guest
(or a compatible binloader). Run it only after GoldHEN/HEN is active. The
payload writes one line to its output log, for example:

```
APEX_PS4_SOUTHBRIDGE_ID=0x40100 (Belize2 A0)
```

Supported IDs:
- `0x10100`, `0x10200`, `0x10300`: Aeolia
- `0x20100`, `0x20200`: Belize
- `0x30100`, `0x30200`, `0x30201`: Baikal
- `0x40100`: Belize 2

This identifies the southbridge family/revision, not the exact CUH model.
It does not choose, install, or boot a Linux kernel. Kernel selection remains
blocked until the matching kernel asset and exact-console boot result are
validated. The payload must be tested on a real console before being treated
as production-ready.
