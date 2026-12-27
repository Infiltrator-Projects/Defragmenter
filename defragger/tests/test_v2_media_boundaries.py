#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check that incomplete legacy images cannot trigger a V2 write.

The positive tests use complete format-provider corpora. These partial
scanner fixtures lack valid volume structures and are negative controls.
"""
from pathlib import Path
import os
import tempfile
from common_v2_relayout import BUILD, digest, run
from ntfs_test_fixture import make_image
from test_xfs_writer import _minimal_xfs
from test_hfs_native import _make_fragmented_hfs, _be16


def refuse(image, fs):
    worker = Path(os.environ.get("DEFRAGMENTER_" + fs.upper() + "_WORKER",
                                 BUILD / ("defragmenter-" + fs + "-worker")))
    original = digest(image)
    for mode in ("defrag", "growth-defrag", "recover"):
        run(worker, mode, image, "--write", "--confirm", image, reject=True)
        assert digest(image) == original, (image.name, mode)


def test_incomplete_media():
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name, extra in (("dirty", {"volume_flags": 1}),
                            ("ads", {"named_ads": True}),
                            ("fixed", {"fixed_attribute_list_stream": True})):
            image = work / (name + ".img")
            make_image(image, fragmented_data=True, directory_data=True, **extra)
            refuse(image, "ntfs")
        image = work / "incomplete-xfs.img"
        _minimal_xfs(image)
        refuse(image, "xfs")
        image = work / "unclean-hfs.img"
        _make_fragmented_hfs(image)
        data = bytearray(image.read_bytes())
        _be16(data, 1024 + 10, 0)
        image.write_bytes(data)
        refuse(image, "hfs")
    print("NTFS, XFS and HFS refused incomplete or unsafe volumes byte-for-byte")


if __name__ == "__main__":
    test_incomplete_media()
