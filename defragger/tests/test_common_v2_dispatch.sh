#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Nonprivileged disposable-media Common V2 provider test.
set -euo pipefail
engine=$1
module=$2
no_recovery_module=$3
broken_map_module=$4
mapper=$5
root=$(mktemp -d /tmp/defrag-v2-dispatch-XXXXXXXX)
trap 'rm -rf -- "$root"' EXIT
chmod 700 "$root"
mkdir -p -m 700 "$root/Libraries/Filesystems"
cp -- "$module" "$root/Libraries/Filesystems/TESTV2.so"
chmod 700 "$root/Libraries/Filesystems/TESTV2.so"
export IFS_TEST_MODULE_PARENT="$root"

"$engine" --list-installed-modules > "$root/list.json"
grep -Fq '"format_id":"testv2"' "$root/list.json"
grep -Fq '"capabilities":31' "$root/list.json"
# The original CORE table remains valid throughout a rolling V2 upgrade.
grep -Fq '"separate_identity":false' "$root/list.json"

device="$root/sample.img"
truncate -s 1048576 "$device"
printf 'TESTV2FS' | dd of="$device" bs=1 conv=notrunc status=none

# Mutating through a valid, trusted V2 provider without an exact target
# confirmation must be rejected before any filesystem block is modified.
original=$(sha256sum "$device" | cut -d' ' -f1)
for op in map-catalogue analyse analyse-json; do
    for arg in --sysv-layout=xenix-v7-be --path=/FILE --write; do
        if "$engine" "$op" "$device" --filesystem testv2 "$arg" > /dev/null 2>&1; then
            echo "unexpected argument accepted: $op $arg" >&2
            exit 1
        fi
    done
done
test "$original" = "$(sha256sum "$device" | cut -d' ' -f1)"
if "$engine" defrag "$device" --filesystem testv2 --path=/FILE \
   > /dev/null 2>&1; then
    echo "Unconfirmed strict V2 mutation was accepted" >&2; exit 1
fi
test "$original" = "$(sha256sum "$device" | cut -d' ' -f1)"
if "$engine" defrag "$device" --filesystem testv2 --path=/FILE \
   --write --confirm "$root/unrelated.img" > /dev/null 2>&1; then
    echo "Mismatched strict V2 target confirmation was accepted" >&2; exit 1
fi
test "$original" = "$(sha256sum "$device" | cut -d ' ' -f1)"

# Unavailable aliases must never fall back to an unrelated provider.
for alias in fat vfat msdos affs amiga ufs 4.2bsd smartfilesystem; do
    if "$engine" defrag "$device" --filesystem "$alias" --write --confirm "$device" >/dev/null 2>&1; then
        echo "Unqualified generic alias accepted: $alias" >&2;exit 1
    fi
done
test "$original" = "$(sha256sum "$device" | cut -d' ' -f1)"

# A complete explicit lease/consent must invoke real V2 plan/execute/verify.
"$engine" defrag "$device" --filesystem testv2 --path=/FILE \
   --write --confirm "$device" > "$root/output.txt"
grep -Fq 'durably synced' "$root/output.txt"
actual=$(dd if="$device" bs=1 skip=64 count=4 status=none)
test "$actual" = 'MOVE'

# Recovery has a different provider callback but still requires a writable
# lease, durable sync and correct mount identification.
"$engine" recover "$device" --filesystem testv2 \
   --write --confirm "$device" > "$root/output.txt"
grep -Fq 'durably synced' "$root/output.txt"
actual=$(dd if="$device" bs=1 skip=80 count=4 status=none)
test "$actual" = 'REST'

# Untrusted traversal and invalid filesystem-local paths must fail closed.
if "$engine" defrag "$device" --filesystem testv2 --path=/../FILE \
   --write --confirm "$device" > /dev/null 2>&1; then
    echo "Unsafe path was accepted" >&2; exit 1
fi
before=$(sha256sum "$device" | cut -d' ' -f1)
# Absence of --path means the filesystem root: a whole-volume operation.
"$engine" defrag "$device" --filesystem testv2 \
   --write --confirm "$device" > "$root/output.txt"
grep -Fq 'durably synced' "$root/output.txt"
# The catalogue consumes actual V2 directory entries and file extent maps.
"$engine" map-catalogue "$device" --filesystem testv2 > "$root/catalogue.json"
grep -Fq '"abi":2' "$root/catalogue.json"
grep -Fq '"file_extents":[[64,68,0]]' "$root/catalogue.json"
grep -Fq '"regular_files":1' "$root/catalogue.json"
grep -Fq '"allocation_ranges":[[0,512,2],[512,1048576,1]]' "$root/catalogue.json"
grep -Fq '"allocation_unknown_bytes":0' "$root/catalogue.json"
grep -Fq '"allocation_free_bytes":1048064' "$root/catalogue.json"
grep -Fq '"provider_plan_preflight":true' "$root/catalogue.json"
grep -Fq '"defrag_qualified":true' "$root/catalogue.json"
grep -Fq '"growth_qualified":true' "$root/catalogue.json"
# Valid partial allocation remains explicitly unknown. A contradictory map
# must fail without publishing even a partial catalogue or writing the image.
partial="$root/partial.img"
cp "$device" "$partial"
printf U | dd of="$partial" bs=1 seek=96 conv=notrunc status=none
"$engine" map-catalogue "$partial" --filesystem testv2 > "$root/partial.json"
grep -Fq '"allocation_unknown_bytes":512' "$root/partial.json"
grep -Fq '"allocation_free_bytes":1047552' "$root/partial.json"
printf X | dd of="$partial" bs=1 seek=96 conv=notrunc status=none
partial_before=$(sha256sum "$partial" | cut -d' ' -f1)
if "$engine" map-catalogue "$partial" --filesystem testv2 > "$root/contradiction.json" 2>/dev/null; then
    echo "Contradictory partial allocation accounting accepted" >&2; exit 1
fi
test ! -s "$root/contradiction.json"
test "$partial_before" = "$(sha256sum "$partial" | cut -d' ' -f1)"

# Both public analysis entry points must emit real V2 JSON, not a legacy
# status string. The path map must retain all 33 extents across two pages.
"$engine" analyse-json "$device" --filesystem testv2 > "$root/analysis.json"
cmp "$root/catalogue.json" "$root/analysis.json"
# Discovery needs no filesystem name, registry entry or particular filename.
mv "$root/Libraries/Filesystems/TESTV2.so" "$root/Libraries/Filesystems/ARBITRARY.so"
"$engine" analyse-json "$device" > "$root/auto.json"
cmp "$root/catalogue.json" "$root/auto.json"
"$mapper" --list-backends > "$root/backends.json"
grep -Fq '"id":"testv2"' "$root/backends.json"
"$mapper" "$device" --probe > "$root/probe.json"
grep -Fq '"filesystem":"testv2"' "$root/probe.json"
grep -Fq '"validation":"not_requested"' "$root/probe.json"
"$mapper" "$device" --validate > "$root/validate.json"
grep -Fq '"validation":"passed"' "$root/validate.json"
grep -Fq '"defrag_qualified":false' "$root/validate.json"
# An installed, broken registry must never trigger a second local election.
printf invalid > "$root/Libraries/Filesystem.so"
if "$mapper" "$device" --probe >/dev/null 2>&1; then
    echo "An unusable installed registry was ignored" >&2; exit 1
fi
rm "$root/Libraries/Filesystem.so"
"$mapper" "$device" --cells 4 > "$root/map.json"
grep -Fq '"backend_id":"testv2"' "$root/map.json"
grep -Fq '"unknown_bytes":0' "$root/map.json"
mv "$root/Libraries/Filesystems/ARBITRARY.so" "$root/Libraries/Filesystems/TESTV2.so"
"$engine" map "$device" --filesystem testv2 > "$root/output.txt"
grep -Fq '"extent_count":33' "$root/output.txt"
grep -Fq '[128,192,4,0]' "$root/output.txt"
"$engine" map "$device" --filesystem testv2 --path=/FILE > "$root/output.txt"
grep -Fq '"extents":[[0,64,4,0]]' "$root/output.txt"
grep -Fq '"extent_count":1' "$root/output.txt"
after=$(sha256sum "$device" | cut -d' ' -f1)
test "$before" = "$after"
if "$engine" defrag "$device" --filesystem testv2 --path= \
   --write --confirm "$device" > /dev/null 2>&1; then
    echo "Empty V2 path was accepted" >&2; exit 1
fi

# Both competing modules are trusted, but duplicate format ownership must
# be rejected rather than choosing one arbitrarily.
cp -- "$module" "$root/Libraries/Filesystems/DUPLICATE.so"
if "$engine" defrag "$device" --filesystem testv2 --path=/FILE \
   --write --confirm "$device" > /dev/null 2>&1; then
    echo "Duplicate V2 providers were accepted" >&2; exit 1
fi
if "$engine" defrag "$device" --write --confirm "$device" >/dev/null 2>&1; then
    echo "Ambiguous automatic detection accepted" >&2; exit 1
fi
rm -f "$root/Libraries/Filesystems/DUPLICATE.so"

# A valid V2 provider may implement planning, execution, verification and
# mapping without supporting journal recovery. Discovery and mutation must
# succeed, while explicit recovery must fail without touching the medium.
cp -- "$no_recovery_module" "$root/Libraries/Filesystems/TESTV2NORECOV.so"
chmod 700 "$root/Libraries/Filesystems/TESTV2NORECOV.so"
"$engine" --list-installed-modules > "$root/list.json"
grep -Fq '"format_id":"testv2nr"' "$root/list.json"
"$engine" defrag "$device" --filesystem testv2nr --path=/FILE \
  --write --confirm "$device" > "$root/output.txt"
grep -Fq 'durably synced' "$root/output.txt"
"$engine" map "$device" --filesystem testv2nr > "$root/output.txt"
grep -Fq '"extent_count":33' "$root/output.txt"
before_no_recover=$(sha256sum "$device" | cut -d' ' -f1)
if "$engine" recover "$device" --filesystem testv2nr \
   --write --confirm "$device" > /dev/null 2>&1; then
    echo "Unsupported strict V2 recovery was accepted" >&2; exit 1
fi
test "$before_no_recover" = "$(sha256sum "$device" | cut -d' ' -f1)"
rm -f "$root/Libraries/Filesystems/TESTV2NORECOV.so"

# A provider returning one short MAP page and then CORRUPT must fail.
# Short successful batches are not IFS_FS_END. Keep image unchanged.
cp -- "$broken_map_module" "$root/Libraries/Filesystems/TESTV2BROKENMAP.so"
chmod 700 "$root/Libraries/Filesystems/TESTV2BROKENMAP.so"
before_broken=$(sha256sum "$device" | cut -d' ' -f1)
if "$engine" map "$device" --filesystem testv2bad > /dev/null 2>&1; then
    echo "Incomplete Common V2 map was incorrectly reported as success" >&2
    exit 1
fi
test "$before_broken" = "$(sha256sum "$device" | cut -d' ' -f1)"
if "$engine" map-catalogue "$device" --filesystem testv2bad > "$root/invalid-catalogue.json" 2>/dev/null; then
    echo "Premature allocation END was accepted" >&2;exit 1
fi
test ! -s "$root/invalid-catalogue.json"
test "$before_broken" = "$(sha256sum "$device" | cut -d' ' -f1)"
rm -f "$root/Libraries/Filesystems/TESTV2BROKENMAP.so"

# The image is not exFAT/FAT and only the V2 test provider recognises it.
if "$engine" defrag "$device" --filesystem notinstalled --path=/FILE \
   --write --confirm "$device" > /dev/null 2>&1; then
    echo "Unknown provider accepted" >&2;exit 1
fi
after=$(sha256sum "$device" | cut -d' ' -f1)
test "$before" = "$after"
rm -f "$root/Libraries/Filesystems/TESTV2.so"
"$mapper" --list-backends > "$root/empty.json"
grep -Fq '"backends":[]' "$root/empty.json"
if "$mapper" "$device" --probe >/dev/null 2>&1; then
    echo "Removed provider still discoverable" >&2; exit 1
fi
echo 'DEFRAGGER-STRICT-COMMON-V2-TRUST-EXECUTE-VERIFY-RECOVER-PASS'
