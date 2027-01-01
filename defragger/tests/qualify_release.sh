#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Run from the checkout root. Only disposable regular files are accepted.
set -euo pipefail
export LC_ALL=C
case "${1:-}" in
  sector|media|stage) mode=$1 ;;
  *) echo "Usage: bash $0 {sector|media|stage} FORMAT_ID" >&2; exit 2 ;;
esac
test "$#" -eq 2
pins=defragger/tests/qualified-releases.tsv
test "$(awk -v id="$2" '$2==id{n++}END{print n+0}' "$pins")" = 1
read -r repo id tag digest asset source binary < <(awk -v id="$2" '$2==id' "$pins")
[[ $repo =~ ^Filesystem-[A-Za-z0-9-]+$ && $id =~ ^[a-z0-9]+$ ]]
[[ $asset =~ ^[A-Za-z0-9.+_~-]+\.deb$ && $digest =~ ^[0-9a-f]{64}$ ]]
[[ $tag =~ ^v[0-9.]+$ && $source =~ ^[0-9a-f]{40}$ && $binary =~ ^[0-9a-f]{64}$ ]]
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
echo "$repo $tag source=$source"
curl -fsSL --retry 4 --proto '=https' --proto-redir '=https' --max-time 120 \
  "https://github.com/Infiltrator-Projects/$repo/releases/download/$tag/$asset" -o "$work/$asset"
echo "$digest  $work/$asset" | sha256sum -c -
for field in Depends Pre-Depends; do
  value=$(dpkg-deb -f "$work/$asset" "$field")
  if [[ -n $value ]]; then echo "Unexpected $field = $value" >&2; exit 1; fi
done
revision=$(dpkg-deb -f "$work/$asset" X-Infiltrator-Source-Revision)
[[ -z $revision || $revision == "$source" ]]
dpkg-deb -x "$work/$asset" "$work/pkg"
export IFS_TEST_MODULE_PARENT="$work/pkg/System"
mapfile -t drivers < <(find "$IFS_TEST_MODULE_PARENT/Libraries/Filesystems" -maxdepth 1 -name '*.so')
test "${#drivers[@]}" = 1
so=${drivers[0]}
test -s "$so" && test ! -L "$so" || exit 1
nm -Du "$so" > "$work/imports"
nm -D --defined-only "$so" > "$work/exports"
readelf -dW "$so" > "$work/dynamic"
readelf -SW "$so" > "$work/sections"
readelf -rW "$so" > "$work/relocations"
test ! -s "$work/imports"
test "$(awk '{print $NF}' "$work/exports")" = infiltrator_filesystem_api_v2
if grep -Eq '\((NEEDED|SONAME)\)' "$work/dynamic" || grep -Fq '.infiltrator_boot' "$work/sections"; then exit 1; fi
awk '/R_X86_64_/ && $3!="R_X86_64_RELATIVE"{print;exit 1}' "$work/relocations"
echo "$binary  $so" | sha256sum -c -
sha256sum "$so"
if [[ $mode == stage ]]; then
  # The real-corpus job must run the same binary that passed the sector
  # checks, even if an upstream project publishes again during the matrix.
  [[ ${FS_REPO:?} == "Infiltrator-Projects/$repo" ]]
  name=$(basename "$so")
  [[ $name =~ ^[A-Za-z0-9_+-]+\.so$ && ( ${MODULE:?} == auto || $MODULE == "$name" ) ]]
  mkdir -m 700 pkg
  install -D -m 0644 "$so" "pkg/System/Libraries/Filesystems/$name"
  echo "STAGED_PROVIDER $id $tag $source $binary"
  exit 0
fi
cd defragger
common=$PWD/shared/infiltratr-common
if [[ $mode == sector ]]; then
  cc -O2 -std=c11 -Wall -Wextra -Werror -I"$common/include" tests/fs_file_lifecycle.c -ldl -o "$work/check"
  for size in 512 512e 4096; do
    echo "Host sector $size"
    "$work/check" "$so" "$id" "$size"
  done
  echo "SECTOR_PASS $id $digest"
  exit 0
fi
sed "s/@DEFRAGMENTER_PACKAGE_VERSION@/$(cat VERSION)/" src/core/version.h.in > "$work/version.h"
# The consumer's testing switch selects a private module directory.
# All corpus, mutation and interruption code is the upstream worker.
cc -O2 -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 -DIFS_MODULE_TESTING \
  -Itest_media -Inative -Isrc/core -I"$work" -I"$common/include" \
  -ffunction-sections -fdata-sections -Wl,--gc-sections \
  tests/test_test_media_raw.c tests/test_media_catalogue_fixture.c \
  test_media/test_media_{raw,core,common_v2,reserved}.c \
  native/filesystem_module_host.c src/core/ld_*.c \
  "$common"/src/{arithmetic,core,token,posix,posix_io,posix_path,filesystem_module_loader,format,escape,posix_numeric}.c \
  -o "$work/media" -lpthread -lcrypto -ldl -lm
for op in preflight preflight-corpus; do "$work/media" "$op" "$id"; done
for op in qualify-create verify; do "$work/media" "$op" "$id" "$work/corpus.img"; done
if [[ $id != swap && $id != swap0 ]]; then
  for op in verify-corruption qualify-defrag; do "$work/media" "$op" "$id" "$work/corpus.img"; done
  for op in qualify-create qualify-growth; do "$work/media" "$op" "$id" "$work/growth.img"; done
  for op in preflight-mutations qualify-recovery; do "$work/media" "$op" "$id"; done
fi
echo "MEDIA_PASS $id $digest"
