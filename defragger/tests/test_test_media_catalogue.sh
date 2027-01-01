#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
test_program=$1
first=$2
second=$3
manual=$4
temp=$(mktemp -d)
trap 'rm -rf -- "$temp"' EXIT
chmod 700 "$temp"
export IFS_TEST_MODULE_PARENT="$temp"
"$test_program" 0
mkdir -p -m 700 "$temp/Libraries/Filesystems"
"$test_program" 0
install -m 0600 "$first" "$temp/Libraries/Filesystems/UNRELATED_FILENAME.so"
one=$("$test_program" 1)
install -m 0600 "$second" "$temp/Libraries/Filesystems/ANOTHER.so"
two=$("$test_program" 2)
test "$one" != "$two"
mv "$temp/Libraries/Filesystems/UNRELATED_FILENAME.so" "$temp/Libraries/Filesystems/Z.so"
test "$two" = "$("$test_program" 2)"
install -m 0600 "$first" "$temp/Libraries/Filesystems/DUPLICATE.so"
"$test_program" 0
rm "$temp/Libraries/Filesystems/DUPLICATE.so" "$temp/Libraries/Filesystems/ANOTHER.so"
install -m 0600 "$manual" "$temp/Libraries/Filesystems/READ_ONLY.so"
"$test_program" 1 manual
rm "$temp/Libraries/Filesystems/READ_ONLY.so" "$temp/Libraries/Filesystems/Z.so"
"$test_program" 0
echo 'TEST-MEDIA-DYNAMIC-COMMON-V2-CATALOGUE-PASS'
