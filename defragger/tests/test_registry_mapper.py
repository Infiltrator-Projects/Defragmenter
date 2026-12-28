#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the authoritative native registry and mapper interface."""

from __future__ import annotations

import json
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = Path(os.environ.get("DEFRAGMENTER_BUILD_DIR", str(ROOT / "build")))
from test_architecture import _consumer, _backends_by_id, _installed

MAPPER = _consumer("mapper")
assert MAPPER.is_file(), f"missing native mapper: {MAPPER}"

listed_result = subprocess.run(
    [str(MAPPER), "--list-backends"],
    text=True,
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
    check=True,
)
payload = json.loads(listed_result.stdout)
assert payload["schema"] == 2
manifest = payload["backends"]
engine = _backends_by_id()
installed = _installed()
assert len(manifest) == len(engine) == len(installed)
assert {item["id"]: item for item in manifest} == engine
assert set(engine) == set(installed)
# Read-only physical media can expose maps without a file namespace.
for item in manifest:
    if installed[item["id"]]["capabilities"] & 1:
        assert item["capabilities"] & 3 == 3
for swap_id in ("swap", "swap0"):
    assert engine[swap_id]["operations"] == []
    assert not engine[swap_id]["capabilities"] & ~3
assert {"ext2", "ext3", "ext4", "minix3", "ufs1", "ufs2"} <= set(engine)

equals_form = subprocess.run(
    [str(MAPPER), "--list-backends", "--fstype=ntfs", "--cells=128"],
    text=True,
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
    check=True,
)
assert json.loads(equals_form.stdout)["backends"] == manifest

for bad_cells in ("-1", "0", "128junk", "+128", "1048577"):
    rejected = subprocess.run(
        [str(MAPPER), "--list-backends", "--cells", bad_cells],
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    assert rejected.returncode == 2, f"native mapper accepted invalid --cells {bad_cells!r}"

rejected_equals = subprocess.run(
    [str(MAPPER), "--list-backends", "--cells=-1"],
    text=True,
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
)
assert rejected_equals.returncode == 2

with tempfile.TemporaryDirectory(prefix="defragger-fat-map-") as temp_dir:
    fixture = BUILD / "defragmenter-test-media-raw-test"
    assert fixture.is_file(), f"missing Common V2 test-media consumer: {fixture}"
    for variant in ("fat12", "fat16"):
        fat_image = Path(temp_dir) / f"{variant}.img"
        subprocess.run(
            [
                str(fixture),
                "create",
                variant,
                str(fat_image),
            ],
            check=True,
            stdout=subprocess.DEVNULL,
        )
        probe = subprocess.run(
            [str(MAPPER), str(fat_image), "--probe"],
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=True,
        )
        probe_payload = json.loads(probe.stdout)
        assert probe_payload["filesystem"] == variant
        assert probe_payload["backend_id"] == variant

        mapped = subprocess.run(
            [str(MAPPER), str(fat_image), "--fstype", variant, "--cells", "128"],
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=True,
        )
        allocation = json.loads(mapped.stdout)
        assert allocation["backend_id"] == variant
        assert allocation["total_units"] * allocation["unit_size"] == fat_image.stat().st_size
        assert allocation["map_accuracy"] == "exact-allocation"
        assert allocation["unknown_bytes"] == 0
        assert allocation["allocated_bytes"] > 0 and allocation["free_bytes"] > 0
        assert allocation["used_bytes"] + allocation["free_bytes"] == allocation["total_bytes"]
        assert allocation["fragmented_files"] == 8
        assert allocation["cell_count"] == len(allocation["cells"])

        # Generic FAT names are routing hints only. The native parser remains
        # authoritative for the actual FAT width and an explicit wrong width
        # must fail closed.
        for generic in ("vfat", "fat", "msdos"):
            detected = subprocess.run(
                [str(MAPPER), str(fat_image), "--fstype", generic, "--cells", "128"],
                check=True,
                capture_output=True,
                text=True,
            )
            assert json.loads(detected.stdout)["backend_id"] == variant
        mismatch = subprocess.run(
            [str(MAPPER), str(fat_image), "--fstype", "fat32"],
            capture_output=True,
        )
        assert mismatch.returncode != 0, "explicit wrong FAT identity must fail"

    large_image = Path(temp_dir) / "large-fat32.img"
    subprocess.run(
        [
            str(fixture),
            "create",
            "fat32",
            str(large_image),
        ],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    # The provider, not the consumer, determines allocation-unit geometry.
    geometry = json.loads(subprocess.check_output([str(MAPPER), str(large_image), "--fstype", "fat32", "--cells", "8"], text=True))
    requested_cells = min(800000, int(geometry["total_units"]))
    assert requested_cells > 128, geometry
    with (Path(temp_dir) / "large-map.json").open("w+") as output:
        subprocess.run(
            [
                str(MAPPER), str(large_image), "--fstype", "vfat",
                "--cells", str(requested_cells),
            ],
            stdout=output,
            stderr=subprocess.PIPE,
            text=True,
            check=True,
            timeout=120,
        )
        if requested_cells == 800000:
            assert output.tell() > 64 * 1024 * 1024
        output.seek(0)
        large_map = json.load(output)
    assert large_map["backend_id"] == "fat32"
    assert large_map["cell_count"] == len(large_map["cells"]) == requested_cells

invalid = subprocess.run(
    [str(MAPPER), "/dev/null", "--fstype", "ntfs", "--cells", "128"],
    text=True,
    stdout=subprocess.PIPE,
    stderr=subprocess.PIPE,
)
assert invalid.returncode != 0
assert invalid.stderr.strip()

print("authoritative native registry and mapper tests passed")
