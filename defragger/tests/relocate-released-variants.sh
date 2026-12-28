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
COMMON_INCLUDE_DIR="$common" bash "$boot/tests/released-readers.sh" "$work/drivers" sysv ofs ffs pfs3 vmfs
source "$boot/tests/released-variants.sh"
export IFS_TEST_MODULE_PARENT="$work/drivers/installed"
mkdir -m700 -p "$IFS_TEST_MODULE_PARENT/Filesystems"
payload=$work/drivers/random.bin
volume=$work/target.img
check_one() {
    local id=$1 selector=$2 sector=$3 so=$4
    local -a extra args=(--filesystem "$id" "--sector-bytes=$sector")
    local option= expected= op bad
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
    echo "Relocating $id selector=$selector sector=$sector"
    "$work/drivers/create" "$so" "$id" "$sector" "$volume" /KERNEL.EFI "$payload"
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
    "$engine" map "$volume" "${args[@]}" --path=/KERNEL.EFI > "$work/map.json"
    python3 -m json.tool "$work/map.json" >/dev/null
    for op in defrag growth-defrag; do
        "$engine" "$op" "$volume" "${args[@]}" --write --confirm "$volume"
        "$work/drivers/check" "$so" "$id" "$volume" "$payload" /KERNEL.EFI "$sector"
        echo "RELOCATION_PASS $id $selector $sector $op"
    done
    rm -- "$volume"
}
for id in sysv ofs ffs pfs3 vmfs; do
    so=$(echo "$work/drivers/$id/"*.so)
    [[ -f $so && ! -L $so ]]
    install -m 700 "$so" "$IFS_TEST_MODULE_PARENT/Filesystems/"
    if [[ $id == sysv ]]; then
        variants=({1..32})
    else
        media_variants "$id"
        variants=(default "${variants[@]}")
    fi
    for selector in "${variants[@]}"; do
        for sector in 512 4096; do
            check_one "$id" "$selector" "$sector" "$so"
        done
    done
done
