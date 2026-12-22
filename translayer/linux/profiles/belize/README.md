# APEX PS4 Belize kernel profile

## First baseline candidate

The initial, checksum-pinned candidate is **Strawberry 7.1.7 General** from the public [PS4-Linux v1.0 release](https://github.com/X-F1REBALL-X/PS4-Linux/releases/tag/v1.0).

| Field | Value |
|---|---|
| Kernel asset | `bzImage-belize-7.1.7` |
| Release | `X-F1REBALL-X/PS4-Linux@v1.0` |
| Size | 20,415,488 bytes |
| SHA-256 | `072113898347932c34888cfdc7556953ee27233c0727cc45f419a57119242480` |
| Published test | CUH-7116B PS4 Pro, Belize, FW 13.52, GoldHEN |
| Published result | Works on that one tested console |
| APEX result | Not yet tested |

The release states that its loader covers firmware 5.05–13.52, which includes the project's 11.50 target. This is a declared loader range, not proof that this kernel has booted on the user's console or on every Belize board.

## Newer alternative

The PS4 Linux Tutorial currently lists Strawberry **7.3.4 General** as recommended and lists Belize among its compatible southbridges. It is recorded as a follow-up candidate, not the initial baseline: APEX must pin the exact upstream source revision and verify it on the target hardware before replacing 7.1.7.

## Hardware identity gates

- Standard Belize and Belize 2 are separate variants. The standard Belize marking is `CXD90036G`; when Linux is already running, published standard-Belize PCI IDs are `104d:90c8` through `104d:90cf`.
- The CUH model is still required to identify Phat/Slim/Pro and the GPU family. PS4 Pro uses Gladius; original/Slim models use Liverpool.
- Do not select Baikal kernels or modules for this profile.
- Do not mark the candidate supported until boot, graphics, audio, input, network, storage and thermal checks have been recorded on the user's actual console.

## Reproducibility and licensing

The external kernel is downloaded at build time from the upstream release URL and checked against both its recorded byte size and SHA-256. It is not committed into this repository. Preserve upstream attribution and the kernel source/license trail; do not alter or repackage the binary as an APEX-owned kernel.

The release maintainer identifies the supplied kernels as unmodified components belonging to their authors. The Strawberry source lineage publishes GPL-2.0 licensing. Before APEX distributes a modified kernel, record the exact source commit, patch set, configuration and corresponding source obligations.
