# Defragmenter implementation

This is the CMake project root. [The product README](../README.md) covers operations, installers and release policy. `VERSION` is the sole source-version file; the current executable/support truth is in code and tests.

## Filesystem support

All write capability is limited to the parser's **explicitly qualified, clean and recoverable subset**. “Yes” is not blanket support for arbitrary filesystem features.

| Family | Analyse | Defragment / rounded-up 10% Growth / Recover |
| --- | --- | --- |
| FAT12 / FAT16 / FAT32 | Exact supported volumes | Yes, matching authoritative `.so` required |
| exFAT | Exact supported volumes | Yes, verified exFAT.so |
| NTFS | Exact supported volumes | Yes, fail-closed preflight; unsupported streams refused |
| EXT2 / EXT3 / EXT4 | Exact supported volumes | Yes, qualified subset and independently checked modules |
| XFS v4 / v5 | Exact supported volumes | Yes, qualified raw-layout subset |
| Amiga OFS / FFS | Exact supported volumes | Yes, verified OFS.so / FFS.so |
| Amiga SFS0 / SFS2 | Exact supported volumes | Yes, qualified layout subsets |
| Amiga PFS3 | Exact supported volumes | Yes, bounded supported subset |
| Classic HFS / HFS+ / HFSX | Exact supported volumes | Yes, clean supported subsets |
| Btrfs | Exact bounded single-device subset | Yes, bounded unshared supported subset |
| APFS | Exact bounded checkpoint/spaceman subset | Yes, supported unencrypted/unshared subset |
| Minix v1 / v2 / v3 | Exact supported volumes | Yes, bounded staged writer |
| UFS1 / UFS2 | Exact bounded cylinder-group subset | Yes, clean, non-journalled, snapshot-free subset |
| VMFS / VMFS6 | Validated native profiles | Yes, including a read-only preview with VMFS 0.4.8 and VMFS6 0.3.8 |
| ZFS | Supported native image profile | Yes, limited to the driver’s validated layout |
| ADFS, BFS, BeFS, CP/M, EFS, FOS, HPFS, OMFS, QNX4, QNX6, ReiserFS, SysV, UDF | Supported native profiles | Subject to an exact map and a successful driver plan |
| Bcachefs, F2FS, GFS2, JFS, NILFS2, OCFS2 | Supported native profiles | Subject to an exact map and a successful driver plan |
| Linux swap | Exact inactive / aggregate active analysis | **No — analysis only** |

The desktop requests separate read-only plans for ordinary defragmentation and 10% growth. It discards both plans after analysis. When you start an operation, Defragger rechecks the offline volume and obtains a fresh plan on an exclusive writer. A successful preview does not grant permission to write.

A missing, untrusted or incompatible required `.so` rejects the operation. Module identity, format, ABI, mounted state and target identity are rechecked at the corresponding trust boundaries. Legacy format code is not a silent production fallback. See [module ownership](../docs/FILESYSTEM_ENGINE_OWNERSHIP.md).

## Source map

| Path | Responsibility |
| --- | --- |
| `native/` | C++17 GTK desktop, one registry, mapper, dispatcher and privileged session |
| `src/core/` | Filesystem-neutral device, identity, mounted-overlap and bounded I/O safety |
| `gui/filesystems/*/native/` | Format-specific native workers or trusted `.so` hosts |
| `test_media/` | Dynamic Common V2 corpus creator and verifier |
| `tests/` | Native regressions, fault injection, independent Python fixture/black-box tools |
| `cmake/` | Native build graph and integration |
| `packaging/` | Generic Debian and CPU-native source installers |
| `shared/infiltratr-common/` | Exact pinned first-party Common dependency |
| `ci/` | Qualification prerequisites and auditable release procedure |

The installed GUI and operation policies are native C/C++; the old Python application graph is not shipped. Stop is cooperative at safe transaction boundaries, and an interrupted operation retains durable recovery state where required.

## Build and qualification

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DLD_ENABLE_WERROR=ON
cmake --build build -j2
ctest --test-dir build --output-on-failure
```

FAT source-unit tests can use `FAT_DEFRAG_SOURCE_DIR` pointing to the matching pinned Filesystems `native/filesystems/fat/defrag` source. Module integration uses isolated, independently built `.so` files and test-only loader paths; tests must never alter live `/System/Libraries/Filesystems` to simulate success. The permanent workflow also executes ASan/UBSan and independent filesystem cases; [Validation](../docs/VALIDATION.md) distinguishes those results from physical-media evidence.

## Test Media and package layout

`defragmenter-test-media` manufactures deliberately fragmented sacrificial disks solely through independent Common V2 providers, without host formatters, signature clearing or mounted target filesystems. A provider must pass actual corpus qualification, including complete native per-file extent maps proving fragmentation of all eight large files, not merely export the V2 ABI. SWAP is format/probe-only because it contains no files. All profiles use one native Common V2 host, including FAT; obsolete per-format adapters and helper executables have been deleted rather than disabled. The deterministic file-bearing corpus has up to 200 MiB of large files, scaled to fit each provider's native capacity, and eight boundary-sized files. Protected schema 3 state binds disk identity and per-slot results; expected bytes come from the compiled corpus. Schema 2 test disks must be rebuilt.

Only `/Programs/Defragmenter` and `/Programs/Defragmenter Test Media` are user-launchable. Internal native workers belong to `/System/Commands/Defragmenter`; independent filesystem `.so` drivers belong to `/System/Libraries/Filesystems`. One illustrated `/System/Resources/Manuals/Programs/Defragmenter.pdf` is installed, with the complete GPL-3.0 licence in its appendix. Source documentation remains in Git. Icons and themes belong to `/System/Resources`, desktop integration to `/usr/share`. The package builder rejects the old `/System/Libraries/Filesystems/Defragmenter` private-worker layout.

For safety requirements and release qualification, read [Architecture](../docs/ARCHITECTURE.md) and [Validation](../docs/VALIDATION.md).

Test Media repair: only creation-capable Common V2 providers enter the partition layout; installed but incomplete providers are reported separately. Build formats, populates and verifies the selected physical disk directly. Qualify Engines also operates on the selected test disk. Disposable image corpus, mutation and recovery fixtures are development-only and are not compiled into the installed worker. Valid differing logical and physical sectors are accepted. The provider still receives actual device geometry. Disposable image qualification is not physical power-loss certification. Use `defragmenter-test-media --check-providers` for exact readiness. Randomized native format options and a whole-disk single-format layout remain outside this correction.

### Partitioning a confirmed test disk

The desktop and Test Media enumerate kernel block nodes directly. Every selected
driver must plan its own slot through the optional Common V2 partition interface.
The first selected driver creates and verifies the mixed partition table once.
A missing operation fails preparation before unmount. Older drivers remain
readable. The worker retains the exclusive disk descriptor across both table
writes and flushes, asks the kernel to reread the result, and verifies every
child device against the planned label, parent, byte offset and length. A failed
write or refresh stops the run without trying another writer. No formatter
starts after a partial table write. Each partition is then formatted by its
selected driver's volume interface. Display units are binary KB, MB and GB.
