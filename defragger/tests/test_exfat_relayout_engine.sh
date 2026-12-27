#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
worker=${1:?exFAT worker path required}
export DEFRAGMENTER_EXFAT_WORKER="$worker"
export DEFRAGMENTER_BUILD_DIR="$(dirname -- "$worker")"
exec python3 "$(dirname -- "$0")/common_v2_relayout.py" exfat
