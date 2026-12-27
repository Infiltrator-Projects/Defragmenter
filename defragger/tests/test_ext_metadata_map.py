#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify EXT filesystem metadata is mapped separately from ordinary allocation."""

from __future__ import annotations

import json
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = Path(os.environ.get("DEFRAGMENTER_BUILD_DIR", ROOT / "build"))


def run_json(program: Path, *arguments: str) -> dict:
    completed = subprocess.run(
        [str(program), *arguments],
        check=True,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    return json.loads(completed.stdout)


def ranges_overlap(left: tuple[int, int], right: tuple[int, int]) -> bool:
    return max(left[0], right[0]) < min(left[1], right[1])


def main() -> None:
    assert not (ROOT / "gui" / "filesystems" / "ext4" / "native").exists(), (
        "EXT filesystem parsing must be owned by external EXT2/3/4.so modules"
    )

    primary = Path(os.environ.get("DEFRAGMENTER_EXT_WORKER", BUILD / "defragmenter-ext-worker"))
    metadata = Path(os.environ.get("DEFRAGMENTER_EXT_METADATA_WORKER", BUILD / "ext-metadata-worker"))
    mapper = Path(os.environ.get("DEFRAGMENTER_MAPPER", BUILD / "defragmenter-mapper"))
    fixture = BUILD / "defragmenter-ext-fixture"
    for program in (primary, metadata, mapper, fixture):
        assert program.is_file(), f"missing native EXT test executable: {program}"


    with tempfile.TemporaryDirectory(prefix="defragmenter-ext-map-") as directory:
        image = Path(directory) / "ext4.img"
        subprocess.run([str(fixture), str(image)], check=True)

        allocation = run_json(primary, "analyse-json", str(image))
        classified = run_json(metadata, "analyse-json", str(image))
        # make_ext4_image.c creates 16 groups of 8192 4 KiB blocks.
        # FLEX_BG puts all 32 bitmaps and 16 inode tables (256 blocks
        # each) directly after the primary superblock and descriptor.
        # SPARSE_SUPER2 puts the two backup pairs in groups 1 and 2.
        block = 4096
        expected = [(0, (2 + 32 + 16 * 256) * block)]
        expected.extend((n * block, (n + 2) * block) for n in (8192, 16384))
        for payload in (classified, allocation):
            assert payload["abi"] == 2 and payload["filesystem"] == "ext4"
            assert payload["device_bytes"] == 16 * 8192 * block == image.stat().st_size
            ranges = payload["allocation_ranges"]
            assert [(a, b) for a, b, state in ranges if state == 3] == expected
            for a, b, state in ranges:
                if state == 1:
                    assert all(not ranges_overlap((a, b), r) for r in expected)
            assert payload["fragmented_files"] >= 2
        assert classified["allocation_ranges"] == allocation["allocation_ranges"]
        mapped = run_json(mapper, str(image), "--fstype", "ext4", "--cells", "8192")
        assert mapped["reserved_bytes"] == sum(b - a for a, b in expected)
        assert mapped["free_bytes"] == allocation["allocation_free_bytes"]
        assert mapped["unknown_bytes"] == allocation["allocation_unknown_bytes"]
        assert mapped["used_bytes"] == mapped["allocated_bytes"] + mapped["reserved_bytes"]
        assert mapped["cell_count"] == len(mapped["cells"]) == 8192
        for cell in mapped["cells"]:
            lo, hi = cell["start"], cell["end"] + 1
            assert cell["reserved"] == sum(
                max(0, min(hi, b) - max(lo, a)) for a, b in expected
            )
            assert cell["bad"] == 0 and cell["reserved"] <= cell["used"]
            assert cell["used"] + cell["free"] + cell["unknown"] == hi - lo

    print("EXT metadata/reserved allocation-map classification tests passed")


if __name__ == "__main__":
    main()
