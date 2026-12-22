# APEX PS4 Multiboot integration

This directory defines the APEX integration boundary for the upstream
[PS4 Multiboot](https://github.com/blue0x1/PS4-Multiboot) project.

## What is integrated here

- A pinned, machine-readable source/compatibility contract in
  `ps4-multiboot-sources.json`.
- Explicit Southbridge-ID-to-kernel-family mapping.
- Mandatory validation gates for exact hardware detection and SHA-256 checks.
- A clear hand-off contract between APEX and the external GoldHEN payload
  loader.

## Boot flow APEX must implement

1. Read the Southbridge ID from the PS4 diagnostic interface.
2. Reject unknown, missing, or ambiguous IDs. CUH model names are not enough.
3. Resolve the matching kernel family using the JSON registry.
4. Obtain the matching kernel, initramfs, boot arguments, and payload from a
   compatible upstream release; verify published checksums before staging.
5. Keep existing boot files intact and require a backup before replacing them.
6. Hand the payload to a supported GoldHEN payload loader.
7. Mark Linux as running only after a real boot acknowledgement from the PS4.

## Important limitation

This commit does **not** embed or execute the upstream payload, and it does
not make the current APEX PKG a Linux bootloader. The upstream project requires
a jailbroken PS4, compatible kernel/initramfs assets, and a payload loader.
Those components must be integrated and tested against each Southbridge and
firmware combination before APEX can advertise one-click Linux boot.

The upstream README reports its own supported firmware range and hardware
test coverage. That is not proof that every APEX target is supported. In
particular, the APEX Belize kernel candidate has passed CI integrity checks,
but has not been boot-tested on the user's CUH-2016B.

## License

The upstream PS4 Multiboot project declares GPL-2.0. Any source code copied
from it must retain the required notices and license terms. This integration
currently links to the upstream project and contains no copied upstream code.
