#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the released worker protocol against provider-created disposable volumes."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

TESTS = Path(__file__).resolve().parent
BUILD = Path(os.environ.get("DEFRAGMENTER_BUILD_DIR", TESTS.parent / "build"))
RAW = BUILD / "defragmenter-test-media-raw-test"
MAPPER = Path(os.environ.get("DEFRAGMENTER_MAPPER", BUILD / "defragmenter-mapper"))


def run(*args, reject=False):
    proc = subprocess.run(list(map(str, args)), text=True, capture_output=True, timeout=900)
    if proc.returncode not in ((1, 2) if reject else (0,)):
        raise AssertionError((args, proc.returncode, proc.stdout[-1200:], proc.stderr[-1200:]))
    return proc.stdout


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").digest()


def protect(worker, image):
    original = digest(image)
    journal = image.with_suffix(".journal")
    journal.write_bytes(b"retired private journal")
    for mode in ("defrag", "growth-defrag", "recover"):
        run(worker, mode, image, reject=True)
        run(worker, mode, image, "--write", "--confirm", journal, reject=True)
        run(worker, mode, image, "--write", "--confirm", image,
            "--journal", journal, reject=True)
    assert digest(image) == original
    assert journal.read_bytes() == b"retired private journal"
    journal.unlink()


def hfs_bitmap(image, ranges):
    # Cross-check every allocation block against the classic MDB and
    # high-bit-first bitmap, independently of provider summary counters.
    with image.open("rb") as stream:
        stream.seek(1024)
        header = stream.read(512)
        assert header[:2] == b"BD"
        unit = int.from_bytes(header[20:24], "big")
        blocks = int.from_bytes(header[18:20], "big")
        start = 512 * int.from_bytes(header[28:30], "big")
        stream.seek(512 * int.from_bytes(header[14:16], "big"))
        bits = stream.read((blocks + 7) // 8)
    expected = [[0, start, 3]]
    free = 0
    for i in range(blocks):
        used = bits[i // 8] & (128 >> (i % 8))
        state = 2 if used else 1
        free += int(not used)
        if expected[-1][2] == state:
            expected[-1][1] += unit
        else:
            lo = start + unit * i
            expected.append([lo, lo + unit, state])
    assert free == int.from_bytes(header[34:36], "big")
    expected.append([start + blocks * unit, image.stat().st_size, 3])
    merged = []
    for lo, hi, state in ranges:
        if merged and merged[-1][1:] == [lo, state]:
            merged[-1][1] = hi
        else:
            merged.append([lo, hi, state])
    assert merged == expected


def inspect(worker, image, fs):
    assert json.loads(run(worker, "identify", image)) == {"filesystem": fs}
    volume = json.loads(run(worker, "volume-info", image))
    data = json.loads(run(worker, "analyse-json", image))
    assert data["abi"] == volume["abi"] == 2
    assert data["filesystem"] == volume["filesystem"] == fs
    assert data["device_bytes"] == image.stat().st_size
    if fs == "hfs":
        hfs_bitmap(image, data["allocation_ranges"])
    assert data["provider_plan_preflight"]
    assert data["defrag_qualified"] and data["growth_qualified"], fs
    mapped = json.loads(run(MAPPER, image, "--fstype", fs, "--cells", "128"))
    assert mapped["filesystem"] == fs and mapped["total_bytes"] == image.stat().st_size
    for field in ("regular_files", "fragmented_files", "defrag_qualified", "growth_qualified"):
        assert mapped[field] == data[field], field
    assert mapped["free_bytes"] == data["allocation_free_bytes"]
    assert mapped["unknown_bytes"] == data["allocation_unknown_bytes"] == 0
    assert sum(c["free"] for c in mapped["cells"]) == mapped["free_bytes"]
    assert sum(c["used"] for c in mapped["cells"]) == mapped["used_bytes"]
    assert any(c["fragmented"] for c in mapped["cells"]) == bool(data["fragmented_files"])
    return data


def execute(worker, op, image):
    run(worker, op, image, "--write", "--confirm", image)


def hfsplus_refusals(work, worker):
    for index, flags in enumerate((("--journaled", "--dirty-journal"),
                                   ("--inconsistent",), ("--reserved14",))):
        image = work / f"invalid{index}.img"
        run(sys.executable, TESTS / "make_hfsplus_fixture.py", image, *flags)
        original = digest(image)
        for op in ("defrag", "growth-defrag"):
            run(worker, op, image, "--write", "--confirm", image, reject=True)
            assert digest(image) == original


def exercise(fs, work):
    family = "ext" if fs == "ext4" else fs
    worker = Path(os.environ.get("DEFRAGMENTER_" + family.upper() + "_WORKER",
                                 BUILD / ("defragmenter-" + family + "-worker")))
    if fs == "hfs":
        run(BUILD / "defragmenter-hfs-native-test", worker)
    if fs == "hfsplus":
        hfsplus_refusals(work, worker)
    for op, proof in (("defrag", "verify-packed"), ("growth-defrag", "verify-growth")):
        image = work / (op + ".img")
        run(RAW, "qualify-create", fs, image)
        before = inspect(worker, image, fs)
        # The NTFS provider also enumerates thirteen system records.
        records = 29 if fs == "ntfs" else 16
        assert before["regular_files"] == records and before["fragmented_files"] >= 8
        protect(worker, image)
        execute(worker, op, image)
        print(fs, op, run(RAW, proof, fs, image).strip(), flush=True)
        after = inspect(worker, image, fs)
        assert after["regular_files"] == records and after["fragmented_files"] == 0
        assert after["file_extents"] != before["file_extents"]
        assert after.get("fragmented_directories", 0) == 0
        if fs == "exfat":
            execute(worker, op, image)
            run(RAW, proof, fs, image)
            repeated = json.loads(run(worker, "analyse-json", image))
            assert repeated["file_extents"] == after["file_extents"], "repeated layout moved data"
            if op == "growth-defrag":
                execute(worker, "defrag", image)
                run(RAW, "verify-packed", fs, image)
        if after["recovery_qualified"]:
            execute(worker, "recover", image)
            run(RAW, "verify", fs, image)
        else:
            original = digest(image)
            run(worker, "recover", image, "--write", "--confirm", image, reject=True)
            assert digest(image) == original
        image.unlink()


if __name__ == "__main__":
    assert len(sys.argv) == 2 and sys.argv[1] in {"exfat", "hfs", "hfsplus", "btrfs", "ext4", "ntfs", "xfs"}
    with tempfile.TemporaryDirectory(prefix="v2-relayout-") as folder:
        exercise(sys.argv[1], Path(folder))
