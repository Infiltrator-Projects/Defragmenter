#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Stage only the release binaries verified against both package and ELF hashes.
# This test never opens a physical device or invokes a disk utility.
set -euo pipefail
export LC_ALL=C
export root="$PWD"
export work
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p -m 700 "$work/modules" "$work/modules/Libraries/Filesystems" "$work/bin"
stage_driver() {
    set -euo pipefail
    local repo=$1 id=$2
    [[ $repo =~ ^Filesystem-[[:alnum:]-]+$ && $id =~ ^[a-z0-9]+$ ]]
    mkdir -m700 "$work/$id"
    cd "$work/$id"
    ln -s "$root/defragger" defragger
    FS_REPO="Infiltrator-Projects/$repo" MODULE=auto bash defragger/tests/qualify_release.sh stage "$id"
    files=(pkg/System/Libraries/Filesystems/*.so)
    [[ ${#files[@]} == 1 ]]
    install -m600 "${files[0]}" "$work/modules/Libraries/Filesystems/"
}
export -f stage_driver
cut -f1,2 defragger/tests/qualified-releases.tsv | xargs -P4 -n2 bash -c 'stage_driver "$1" "$2"' _
files=("$work/modules/Libraries/Filesystems/"*.so)
[[ ${#files[@]} == 48 ]]
printf '%s\n' '#!/bin/sh' 'touch "$work/external-called"' 'exit 99' > "$work/bin/sfdisk"
chmod 700 "$work/bin/sfdisk"
export IFS_TEST_MODULE_PARENT="$work/modules"
PATH="$work/bin:$PATH" defragger/build/defragmenter-test-media-catalogue-test released
test ! -e "$work/external-called"
