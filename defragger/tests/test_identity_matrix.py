# SPDX-License-Identifier: GPL-3.0-or-later
"""Test trusted, locally built modules on newly created regular files only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import hashlib
import json
import os
import struct
import subprocess

EXPECTED = set("""adfs apfs bcachefs befs bfs btrfs cpm efs exfat ext2 ext3 ext4
f2fs fat12 fat16 fat32 ffs fosfat gfs2 hfs hfsplus hpfs jfs minix1 minix2 minix3
nilfs2 ntfs ocfs2 ofs omfs pfs3 qnx4 qnx6 reiserfs sfs sfs2 swap swap0 sysv udf
ufs1 ufs2 vmfs vmfs6 xfs xfs4 zfs""".split())
NEGATIVE = "No installed provider identified a filesystem on this target"


def run(*args, code=0, diagnostic=None):
    result = subprocess.run(args, capture_output=True, text=True, timeout=120)
    if result.returncode != code or (diagnostic and diagnostic not in result.stderr):
        raise RuntimeError(f"{args} returned {result.returncode} {result.stderr} {result.stdout[:200]}")
    return result.stdout


def check(result, name, state):
    row = json.loads(result)
    if (row["filesystem"] != name or row["backend_id"] != name or
            row["identified"] is not True or row["validation"] != state or
            any(row[op + "_qualified"] is not False for op in ("defrag", "growth", "recovery"))):
        raise AssertionError(row)
    if state != "not_requested" and (not row["validation_reason"] or
                                     (row["validation_code"] == 0) != (state == "passed")):
        raise AssertionError(row)


def fixture(path, patches, size=16 << 20):
    with path.open("xb") as file:
        file.truncate(size)
        for offset, data in patches:
            file.seek(offset)
            file.write(data)
    return path


def negative_cases(mapper, directory):
    empty = fixture(directory / "reserved.img", [])
    run(mapper, empty, "--probe", code=1, diagnostic=NEGATIVE)
    run(mapper, empty, "--probe", "--fstype", "ntfs", code=1, diagnostic=NEGATIVE)
    run(mapper, directory / "missing.img", "--probe", code=1, diagnostic="identification incomplete")
    run(mapper, empty, "--probe", "--validate", code=2, diagnostic="usage")
    hpfs = [(8192, struct.pack("<II", 0xf995e849, 0xfa53e9c5))]
    both = fixture(directory / "two.img", hpfs + [(3, b"NTFS    ")])
    run(mapper, both, "--probe", code=1, diagnostic="Multiple matching")
    for name, patches in {
        "ext4": [(1080, b"\x53\xef"), (1116, struct.pack("<II", 4, 0x46))],
        "hpfs": hpfs,
        "udf": [(32769, b"BEA01"), (34817, b"NSR03")],
    }.items():
        image = fixture(directory / (name + "-incomplete.img"), patches)
        before = hashlib.sha256(image.read_bytes()).digest()
        check(run(mapper, image, "--probe"), name, "not_requested")
        check(run(mapper, image, "--validate", code=2), name, "failed")
        mapped = subprocess.run([mapper, image, "--cells", "32"], capture_output=True,
                                text=True, timeout=30)
        if (mapped.returncode not in (1, 2) or name not in mapped.stderr or mapped.stdout or
                before != hashlib.sha256(image.read_bytes()).digest()):
            raise AssertionError((image, mapped))
    floppy = fixture(directory / "dos1.img", [(0, b"\xeb\x00\x90"), (512, b"\xfe\xff\xff")], 320 * 512)
    check(run(mapper, floppy, "--fstype", "vfat", "--probe"), "fat12", "not_requested")
    print("Blank, missing, conflicting signatures, incomplete EXT4/HPFS/UDF and DOS 1.x passed", flush=True)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    for arg in ("mapper", "engine", "identity_image", "module_parent"):
        cli.add_argument(arg, type=lambda v: Path(v).resolve(strict=True))
    args = cli.parse_args()
    os.environ["IFS_TEST_MODULE_PARENT"] = str(args.module_parent)
    providers = args.module_parent / "Libraries" / "Filesystems"
    rows = json.loads(run(args.engine, "--list-installed-modules"))["modules"]
    backends = json.loads(run(args.mapper, "--list-backends"))["backends"]
    if (len(rows) != len(EXPECTED) or {p["format_id"] for p in rows} != EXPECTED or
            len(backends) != len(EXPECTED) or {p["id"] for p in backends} != EXPECTED or
            not all(p["separate_identity"] for p in rows)):
        raise AssertionError("Expected exactly 48 providers with separate identity callbacks")
    with TemporaryDirectory(prefix="identity-v2-") as root:
        directory = Path(root)
        negative_cases(args.mapper, directory)
        choices = 0
        for row in rows:
            name = row["format_id"]
            image = directory / (name + ".img")
            module = (providers / row["filename"]).resolve(strict=True)
            if module.parent != providers:
                raise AssertionError(module)
            run(args.identity_image, module, image)
            check(run(args.mapper, image, "--probe"), name, "not_requested")
            check(run(args.mapper, image, "--validate"), name, "passed")
            # A writer test alone can pass when the desktop cannot enable
            # its buttons. Require both read-only previews on default media.
            layout = json.loads(run(args.mapper, image, "--cells", "256"))
            expected = name not in {"swap", "swap0"}
            if (layout["backend_id"] != name or len(layout["cells"]) != 256 or
                    layout["defrag_qualified"] is not expected or
                    layout["growth_qualified"] is not expected or
                    (expected and (layout["map_accuracy"] != "exact-allocation" or
                                   not layout["provider_plan_preflight"]))):
                raise AssertionError((name, layout.get("defrag_reason"), layout.get("growth_reason")))
            for other in sorted(EXPECTED):
                command = (args.mapper, image, "--probe", "--fstype", other)
                if other == name:
                    check(run(*command), name, "not_requested")
                else:
                    run(*command, code=1, diagnostic=NEGATIVE)
            image.unlink()
            # Each explicitly advertised variant must also identify without
            # being told its layout. Some require options to validate.
            for index, _ in enumerate(row["format_choices"]):
                if len(row["format_choices"]) > 1:
                    run(args.identity_image, module, image, str(index))
                    check(run(args.mapper, image, "--probe"), name, "not_requested")
                    image.unlink()
                choices += 1
    print("PASS both desktop previews on 46 default file volumes and neither on the two swap formats")
    print(f"PASS {choices} provider format choices including default-only providers")
    print(f"PASS {len(rows)} native formats, {len(rows)} auto identifications and validations,"
          f" {len(rows) ** 2} directed probes")


if __name__ == "__main__":
    main()
