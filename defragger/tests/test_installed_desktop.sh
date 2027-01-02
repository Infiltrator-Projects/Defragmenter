#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Run under Xvfb on a disposable runner with the production install paths.
set -euo pipefail
export GDK_BACKEND=x11 NO_AT_BRIDGE=1 G_DEBUG=fatal-criticals
/Programs/Defragmenter &
pid=$!
trap 'kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true' EXIT
for attempt in {1..100}; do
  kill -0 "$pid"
  if xdotool search --all --onlyvisible --pid "$pid" --name 'Defragmenter' >/dev/null 2>&1; then
    break
  fi
  sleep 0.1
done
xdotool search --all --onlyvisible --pid "$pid" --name 'Defragmenter' getwindowname
for library in Intuition GadTools Graphics ASL; do
  grep -Fq "/System/Libraries/Interface/$library.so" "/proc/$pid/maps"
done
sleep 1
kill -0 "$pid"
echo 'PASS installed Defragmenter window with Intuition, GadTools, Graphics and ASL'
