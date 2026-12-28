# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The Pybricks Authors

import struct
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).parent))
import make_bootable_image as mbi  # noqa: E402

UBOOT = b"U" * 1000


def test_rejects_uimage_over_1mib():
    with pytest.raises(SystemExit):
        mbi.make_firmware(UBOOT, b"\0" * (0x100000 + 1))


def test_uimage_placement():
    image = mbi.make_firmware(UBOOT, b"E" * 1000)
    assert image[0x50000:0x50000 + 4] == b"EEEE"
    assert len(image) % (256 * 1024) == 0


def test_extra_layout():
    extra = mbi.make_extra([b"abcde", b"12345678"])
    magic, version, count = struct.unpack("<4sII", extra[:12])
    sizes = struct.unpack("<2I", extra[12:20])
    assert (magic, version, count, sizes) == (b"PBXD", 1, 2, (5, 8))
    header = 12 + 4 * 2
    assert extra[header:header + 5] == b"abcde"
    assert extra[header + 8:header + 16] == b"12345678"  # first blob padded to 8

    image = mbi.make_firmware(UBOOT, b"E" * 1000, extra)
    assert image[0x150000:0x150000 + len(extra)] == extra
    assert len(image) % (256 * 1024) == 0


def test_rejects_extra_over_firmware_buffer():
    # The firmware loads at most 3 MiB of extra data into RAM.
    with pytest.raises(SystemExit):
        mbi.make_firmware(UBOOT, b"E" * 1000, b"X" * (3 * 1024 * 1024 + 1))


def test_no_extra_writes_empty_marker():
    # Without extra data, an empty header replaces any older data in flash.
    image = mbi.make_firmware(UBOOT, b"E" * 1000)
    magic, version, count = struct.unpack("<4sII", image[0x150000:0x15000C])
    assert (magic, version, count) == (b"PBXD", 1, 0)
