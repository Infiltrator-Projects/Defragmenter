#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Use the real operation engine and a disposable module root. BOOT independently
# reloads each image, reads through its firmware adapter and compares payloads.
set -euo pipefail
engine=${1:?operation engine}
boot=${2:?verified BOOT source}
[[ -x $engine && -r $boot/tests/released-readers.sh ]]
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -m700 "$work/drivers"
common="$PWD/defragger/shared/infiltratr-common/include"
pins=defragger/tests/qualified-releases.tsv
# The writer and BOOT reader must consume our package pins. The harness
# checks both the package hash and ELF digest before executing a module.
mkdir "$work/reader"
cp -r "$boot/src" "$boot/tests" "$work/reader/"
boot=$work/reader
cp "$pins" "$boot/tests/qualified-releases.tsv"
providers=(sysv ofs ffs pfs3 vmfs cpm hfsplus qnx6 minix1 minix2 sfs sfs2)
COMMON_INCLUDE_DIR="$common" bash "$boot/tests/released-readers.sh" "$work/drivers" "${providers[@]}"
source "$boot/tests/released-variants.sh"
export IFS_TEST_MODULE_PARENT="$work/drivers/installed"
mkdir -p -m 700 -p "$IFS_TEST_MODULE_PARENT/Libraries/Filesystems"
payload=$work/drivers/random.bin
volume=$work/target.img
check_one() {
    local id=$1 selector=$2 sector=$3 so=$4
    local -a extra args=(--filesystem "$id" "--sector-bytes=$sector")
    local option= expected= op bad path=/KERNEL.EFI
    case "$id" in
        cpm) path=/00/KERNEL.EFI ;;
        ofs|ffs|pfs3|sfs|sfs2) path=/EFI/BOOT/KERNEL.EFI ;;
    esac
    unset BOOT_TEST_SYSV_SELECTOR BOOT_TEST_FORMAT_VARIANT
    if [[ $id == sysv ]]; then
        export BOOT_TEST_SYSV_SELECTOR=$selector
        case "$selector" in
            19) option=pdp-s5-stateless; expected=16 ;;
            21) option=xenix-v7-le; expected=18 ;;
            22) option=xenix-v7-be; expected=19 ;;
        esac
    elif [[ $selector != default ]]; then
        export BOOT_TEST_FORMAT_VARIANT=$selector
    fi
    echo "Relocating $id selector=$selector sector=$sector path=$path"
    "$work/drivers/create" "$so" "$id" "$sector" "$volume" "$path" "$payload"
    if [[ -n $option ]]; then
        sha256sum "$volume" > "$work/original"
        for bad in --sysv-layout= --sysv-layout=unknown "--sysv-layout=$option"; do
            extra=()
            if [[ $bad == "--sysv-layout=$option" ]]; then extra+=("$bad"); fi
            if "$engine" defrag "$volume" "${args[@]}" "${extra[@]}" "$bad" \
                --write --confirm "$volume" >/dev/null 2>&1; then
                echo "duplicate or invalid layout accepted" >&2
                exit 1
            fi
        done
        if "$engine" defrag "$volume" "${args[@]}" "--sysv-layout=$option" >/dev/null 2>&1; then
            echo "missing confirmation accepted" >&2
            exit 1
        fi
        sha256sum -c "$work/original"
        args+=("--sysv-layout=$option")
        "$engine" volume-info "$volume" "${args[@]}" | grep -F "\"variant\":$expected,"
    fi
    "$engine" map "$volume" "${args[@]}" --path="$path" > "$work/map.json"
    python3 -m json.tool "$work/map.json" >/dev/null
    for op in defrag growth-defrag; do
        "$engine" "$op" "$volume" "${args[@]}" --write --confirm "$volume"
        "$work/drivers/check" "$so" "$id" "$volume" "$payload" "$path" "$sector"
        echo "RELOCATION_PASS $id $selector $sector $op"
    done
    rm -- "$volume"
}
for id in "${providers[@]}"; do
    so=$(echo "$work/drivers/$id/"*.so)
    [[ -f $so && ! -L $so ]]
    install -m 700 "$so" "$IFS_TEST_MODULE_PARENT/Libraries/Filesystems/"
done
"$engine" --list-installed-modules > "$work/installed.json"
python3 - "$work/installed.json" <<'PY'
import json, sys
with open(sys.argv[1]) as source:
    data = json.load(source)
expected = dict(sysv=32, ofs=4, ffs=4, pfs3=2, vmfs=2, cpm=4, hfsplus=6,
                qnx6=8, minix1=2, minix2=2, sfs=1, sfs2=1)
seen = set()
for module in data["modules"]:
    name = module["format_id"]
    choices = module["format_choices"]
    if name in seen or len(choices) != expected[name]:
        raise SystemExit(f"Wrong provider choice count for {name}")
    seen.add(name)
    if len({c["format_variant"] for c in choices}) != len(choices):
        raise SystemExit(f"Duplicate selectors for {name}")
    print(name, [(c["format_variant"],c["name"]) for c in choices])
if seen != set(expected):
    raise SystemExit(f"Missing providers {set(expected) - seen}")
PY
for sector in 512 4096; do
    count=0
    for id in "${providers[@]}"; do
        so=$(echo "$work/drivers/$id/"*.so)
        if [[ $id == sysv ]]; then
            variants=({1..32})
        else
            media_variants "$id" "$sector"
            variants=(default "${variants[@]}")
        fi
        for selector in "${variants[@]}"; do
            check_one "$id" "$selector" "$sector" "$so"
            ((++count))
        done
    done
    # The six small-block QNX6 choices reject 4 KiB sectors.
    expected=68
    if [[ $sector == 4096 ]]; then expected=62; fi
    [[ $count == "$expected" ]]
    echo "Verified $count media layouts at $sector bytes with both relocation policies"
done
