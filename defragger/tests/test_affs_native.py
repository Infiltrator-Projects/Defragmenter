#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Real OFS/FFS floppy moves, checked independently of the provider reader."""
import gzip
import os
from pathlib import Path
import struct
import tempfile

from common_v2_relayout import BUILD, TESTS, execute, inspect, protect, run

WORKER = Path(os.environ.get("DEFRAGMENTER_AFFS_WORKER", BUILD / "defragmenter-affs-worker"))


def contents(image, fs, packed=False, growth=False):
    data = image.read_bytes()
    assert len(data) == 1760 * 512
    root = struct.unpack_from(">128I", data, 880 * 512)
    bitmap = struct.unpack_from(">128I", data, root[79] * 512)
    assert not (sum(root) & 0xffffffff or sum(bitmap) & 0xffffffff)

    def free(n):
        assert 2 <= n < 1760
        return bitmap[1 + (n - 2) // 32] & (1 << ((n - 2) % 32))

    files = {}
    # The independent reference disk has three small file headers, with
    # no extension blocks. Index by the original header and file name so
    # a misplaced journal copy can never stand in for a live inode.
    for key in ((866, 875, 893) if fs == "ffs" else (866, 876, 895)):
        offset = key * 512
        words = struct.unpack_from(">128I", data, offset)
        assert not free(key) and words[:2] == (2, key) and words[-1] == 0xfffffffd
        assert sum(words) & 0xffffffff == 0 and not words[126] and 0 < words[2] <= 72
        name = data[offset + 433:offset + 433 + data[offset + 432]]
        blocks = words[77:77 - words[2]:-1]
        if packed:
            assert list(blocks) == list(range(blocks[0], blocks[0] + len(blocks)))
        if growth:
            assert all(free(blocks[-1] + 1 + k) for k in range((len(blocks) + 9) // 10))
        payload = bytearray()
        for i, block in enumerate(blocks, 1):
            assert not free(block)
            raw = data[block * 512:(block + 1) * 512]
            if fs == "ofs":
                head = struct.unpack(">128I", raw)
                assert head[:3] == (8, key, i) and head[3] <= 488
                assert head[4] == (blocks[i] if i < len(blocks) else 0)
                assert sum(head) & 0xffffffff == 0
                raw = raw[24:24 + head[3]]
            payload.extend(raw)
        assert len(payload) >= words[81]
        files[name] = payload[:words[81]]
    assert {k: len(v) for k, v in files.items()} == {
        b"alpha.bin": 4000, b"beta.bin": 7000, b"gamma.bin": 3000}
    return files


def main():
    with tempfile.TemporaryDirectory(prefix="affs-v2-") as folder:
        for fs in ("ofs", "ffs"):
            image = Path(folder) / (fs + ".adf")
            source = TESTS / "fixtures" / ("affs-" + fs + "-fragmented.adf.gz")
            data = gzip.decompress(source.read_bytes())
            for op in ("defrag", "growth-defrag"):
                image.write_bytes(data)
                before = contents(image, fs)
                report = inspect(WORKER, image, fs)
                assert report["regular_files"] == 3 and report["fragmented_files"] == 1
                protect(WORKER, image)
                execute(WORKER, op, image)
                assert inspect(WORKER, image, fs)["fragmented_files"] == 0
                assert contents(image, fs, True, op == "growth-defrag") == before
                execute(WORKER, "recover", image)
                assert contents(image, fs, True, op == "growth-defrag") == before
                print(fs, op, "three payloads, bitmap, headers and clean recovery verified")
            if fs == "ffs":
                # Boot code, an unrecognised locator, a damaged live
                # bitmap or a corrupt root must never be overwritten.
                for offset in (32, 520, 881 * 512 + 4, 880 * 512 + 316):
                    damaged = bytearray(data)
                    damaged[offset] ^= 1
                    image.write_bytes(damaged)
                    run(WORKER, "defrag", image, "--write", "--confirm", image, reject=True)
                    assert image.read_bytes() == damaged


if __name__ == "__main__":
    main()
