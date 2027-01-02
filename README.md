<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Defragmenter

**Defragmenter** is a native C/C++ offline filesystem allocation analyser, defragmenter and recovery application for Linux. It analyses filesystem images and selected unmounted devices; write operations are available only for explicitly qualified filesystem subsets. It does not mount targets or invoke external filesystem defragmentation or repair tools.

**Copyright:** © 1993–2026 Shannon Smith · **Licence:** GPL-3.0-or-later · **Version:** [`defragger/VERSION`](defragger/VERSION)

[![Project quality gate](https://github.com/Infiltrator-Projects/Defragmenter/actions/workflows/quality-gate.yml/badge.svg)](https://github.com/Infiltrator-Projects/Defragmenter/actions/workflows/quality-gate.yml)

## Operations and limits

- **Analyse / Map:** inspect allocation and physical fragmentation without writing.
- **Defragment:** relocate supported movable allocations into a verified canonical layout.
- **Growth Defrag:** as above, with a post-file 10% reserve rounded upward to whole allocation units, where admitted.
- **Recover:** validate and resume/restore a supported interrupted durable transaction.

Available operations depend on the installed filesystem driver and the selected volume. Defragger has exercised ordinary defragmentation on the default test images of 46 file-bearing drivers, including VMFS, VMFS6 and the supported single-volume ZFS profile. The two swap formats have no files to relocate. See [the supported profiles](defragger/README.md) for limits.

A new write operation requires native analysis, target and mounted-overlap checks, a supported plan, durable recovery material and independent post-operation verification. Recover instead requires a valid existing journal; an interrupted filesystem may not be analysable. A desktop label or filesystem-discovery hint never authorises a write.

## Architecture

Defragmenter uses the operating system’s Amiga-style libraries. Expansion enumerates devices. Defragmenter loads `Filesystem.so` and calls `OpenResource("Filesystem.so")` to find the installed filesystem handlers. DOS provides the mounted volume list, a shared handler session, `Info` and `ExNext`. A missing or incompatible handler leaves that format unavailable. Adding a compatible handler does not require rebuilding the application.

Intuition manages windows and confirmations. GadTools supplies controls, Graphics draws the allocation map and ASL handles image selection. GTK hosts the desktop. The application retains responsibility for target identity, mounted-volume checks, bounded I/O, privilege handling, cancellation and verification.

- `defragger/native/`: C++17 GTK desktop, installed-provider discovery, generic mapper, operation dispatcher and privileged-helper control plane. No compiled filesystem catalogue or filesystem-specific map adapters.
- `defragger/src/core/`: C filesystem-neutral target, mounted-overlap, identity and raw-I/O safety.
- `defragger/gui/filesystems/`: native format workers and module hosts, including explicitly bounded transitional engines.
- `defragger/test_media/`: separate native C sacrificial-media construction and raw verification.
- `defragger/tests/`: native regressions and independent Python fixture/black-box drivers. Python is not installed application code.
- `defragger/packaging/`: Debian package and locally compiled `.run` release installers.

The shared [Libraries/Common dependency](https://github.com/Infiltrator-Projects/Libraries) supplies only format-neutral primitives and graphical design contracts; filesystem safety policy remains with its owner. See [Architecture](docs/ARCHITECTURE.md) and [filesystem ownership](docs/FILESYSTEM_ENGINE_OWNERSHIP.md).

## User interface

The native GTK 3 desktop provides Overview, Analyse, Defragment, Growth Defrag, Recover, Test Media and Settings. Day, Night and Follow system modes use the approved Common palette and three checksum-verified shared MB Corpo faces. The allocation map retains left-to-right, top-to-bottom physical order and never invents resolution to fill the canvas. The [UI contract and concept artwork](docs/UI_VISION.md) describe presentation details.

## Test Media

`/Programs/Defragmenter Test Media` builds deliberately fragmented **sacrificial** media. It discovers independent installed Common V2 providers with the required formatting and corpus capabilities; only eligible providers enter the layout. After one confirmation, it replaces the selected disk's partition table, formats the actual partitions through their corresponding SOs, populates native test files and verifies the result. The partition size is capped at 2 GiB or the provider's smaller native maximum, and payload size scales to fit. SWAP is format/probe-only. No temporary filesystem images, corruption injection or relocation tests run during Build Test Disk. Disposable image qualification belongs to development tests. Protected schema 3 state binds the disk identity and per-partition outcomes. Older fixed layouts must be rebuilt.

**Test Media is destructive. Never use it on a system disk or irreplaceable data.** Development and validation require verified backups and disposable targets.

## Build

From `defragger/`:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DLD_ENABLE_WERROR=ON
cmake --build build -j2
ctest --test-dir build --output-on-failure
```

Some isolated module and physical-media qualifications require independently built filesystem `.so` fixtures or additional infrastructure; local CTest alone is not a release qualification. See [Validation](docs/VALIDATION.md).

## Installation and releases

| Published asset | Role |
| --- | --- |
| `Defragmenter-<version>-amd64.deb` | Generic x86-64 Debian package (`defragmenter`). |
| `Defragmenter-<version>-local-folder.run` | Source-based, CPU-native local build and installation. |
| `RELEASE_SHA256SUMS.txt` | Exact checksums for both installers. |

Exactly two user-facing executables are installed: `/Programs/Defragmenter` and `/Programs/Defragmenter Test Media`. Private application helpers belong under `/System/Commands/Defragmenter`, **not** `/System/Libraries/Filesystems`, which is reserved for filesystem modules. The package owns one illustrated manual at `/System/Resources/Manuals/Programs/Defragmenter.pdf`, containing the full GPL licence. Icons and themes belong under `/System/Resources`; Linux desktop metadata stays under `/usr/share`. During an upgrade, the old `Documentation/Defragmenter/` directory is removed only if empty.

The `.run` embeds source from the qualified Git commit and the exact pinned Common commit, never ambient untracked workspace files. Every push is qualified. A `defragger/VERSION` change on `main` requests release publication; manual workflow dispatch can recover an unpublished version. Publication requires successful exact-commit CI, once-built SHA-bound assets and a write-once release identity. No manual audit approval is required. See [Validation](docs/VALIDATION.md).

## Documentation

Start with the [documentation index](docs/README.md) for the engineering philosophy, architecture, decisions, ownership, roadmap, validation, safety status, references and [condensed changelog](CHANGELOG.md).

Full historical release prose remains available from the [published v1.8.0-281 source tag](https://github.com/Infiltrator-Projects/Defragmenter/tree/v1.8.0-281), without being duplicated in the current documentation.

### Ambiguous historical media

Use `--filesystem sysv` with one explicit `--sysv-layout=` value in the operation engine when a layout needs a host hint. Use `pdp-s5-stateless` for PDP-11 System V, `xenix-v7-le` for little-endian V7 XENIX and `xenix-v7-be` for big-endian V7 XENIX. For example, `defragmenter-operation-engine volume-info disk.img --filesystem sysv --sysv-layout=xenix-v7-le` inspects an offline image. The provider must confirm the requested identity before the operation can proceed. Existing write confirmation and exclusive access requirements still apply.
