#!/usr/bin/env python3
# SPDX-License-Identifier: MIT

import argparse
import struct
import sys

# Expected layout of the firmware image:
#
# u-boot.bin can be the first 256KiB from official firmware or a custom U-Boot.
#
# | Image (file)       | Start Addr. | Max. Size         | Notes
# +--------------------+-------------+-------------------+----------
# | u-boot.bin         |         0x0 |  0x40000 (256KiB) |
# | da850-lego-ev3.dtb |     0x40000 |  0x10000 (64KiB)  | Not used.
# | uImage             |     0x50000 | 0x400000 (4MiB)   | Smaller size is allowed.
# | rootfs (squashfs)  |    0x450000 | 0xa00000 (10MiB)  | Not used.


UBOOT_MAX_SIZE = 256 * 1024
UIMAGE_MAX_SIZE = 4 * 1024 * 1024
UIMAGE_OFFSET = 0x50000
FIRMWARE_ROUND_SIZE = 256 * 1024

# The Pybricks u-boot loads exactly this many bytes of the uImage
# ("sf read 0xC1090000 0x50000 0x100000"), so the firmware must not be larger.
# See https://github.com/pybricks/support/issues/2513.
UBOOT_LOAD_SIZE = 0x100000

# Optional extra data (e.g. speech data) is stored right after the area that
# u-boot loads. The firmware loads it from flash at boot. Layout: magic,
# version, count, sizes, then the blobs, each padded to 4 bytes.
EXTRA_OFFSET = UIMAGE_OFFSET + UBOOT_LOAD_SIZE
EXTRA_MAGIC = b"PBXD"
EXTRA_VERSION = 1
# Must match PBDRV_CONFIG_BLOCK_DEVICE_EV3_EXTRA_MAX_SIZE: the firmware loads
# at most this much into RAM.
EXTRA_MAX_SIZE = 3 * 1024 * 1024


def make_extra(blobs: list) -> bytes:
    header = EXTRA_MAGIC + struct.pack("<II", EXTRA_VERSION, len(blobs))
    header += b"".join(struct.pack("<I", len(b)) for b in blobs)
    body = b"".join(b + b"\0" * (-len(b) % 4) for b in blobs)
    return header + body


def make_firmware(uboot_blob: bytes, uimage_blob: bytes, extra_blob: bytes = b"") -> bytes:
    if len(uboot_blob) > UBOOT_MAX_SIZE:
        print(
            f"u-boot file is bigger than 256KiB ({len(uboot_blob)} bytes), it is not safe to use.",
            file=sys.stderr,
        )
        exit(1)

    if len(uimage_blob) > UIMAGE_MAX_SIZE:
        print(
            f"uImage file is too big ({len(uimage_blob)} > {UIMAGE_MAX_SIZE}).",
            file=sys.stderr,
        )
        exit(1)

    if len(uimage_blob) > UBOOT_LOAD_SIZE:
        print(
            f"uImage file is too big for u-boot to load ({len(uimage_blob)} > {UBOOT_LOAD_SIZE}).",
            file=sys.stderr,
        )
        exit(1)

    # Without extra data, store an empty header so that older extra data in
    # flash (e.g. from a previous firmware) is not used.
    if not extra_blob:
        extra_blob = make_extra([])

    if extra_blob:
        if len(extra_blob) > EXTRA_MAX_SIZE:
            print(f"extra data is too big ({len(extra_blob)} > {EXTRA_MAX_SIZE}).", file=sys.stderr)
            exit(1)
        uimage_blob = uimage_blob + b"\0" * (UBOOT_LOAD_SIZE - len(uimage_blob)) + extra_blob

    # Gets combined size, rounded to nearest expected size.
    combined_size = UIMAGE_OFFSET + len(uimage_blob)
    combined_size = (
        (combined_size + FIRMWARE_ROUND_SIZE)
        // FIRMWARE_ROUND_SIZE
        * FIRMWARE_ROUND_SIZE
    )

    # Put it all together.
    padding_uboot = b"\0" * (UIMAGE_OFFSET - len(uboot_blob))
    padding_uimage = b"\0" * (combined_size - UIMAGE_OFFSET - len(uimage_blob))
    return uboot_blob + padding_uboot + uimage_blob + padding_uimage


if __name__ == "__main__":
    parser = argparse.ArgumentParser(
        description="Create a bootable EV3 firmware image from a u-boot and uImage file."
    )
    parser.add_argument(
        "uboot",
        help="The u-boot file, or an official firmware file from which to extract the u-boot.",
    )
    parser.add_argument("uimage", help="The uImage file")
    parser.add_argument("output", help="The output file")
    parser.add_argument("--extra", nargs="*", default=[], help="Files to store after the firmware")
    args = parser.parse_args()

    with (
        open(args.uboot, "rb") as uboot_file,
        open(args.uimage, "rb") as uimage_file,
        open(args.output, "wb") as output_file,
    ):
        extra = make_extra([open(f, "rb").read() for f in args.extra]) if args.extra else b""
        combined = make_firmware(uboot_file.read(), uimage_file.read(), extra)
        output_file.write(combined)
        print(f"Created {args.output} with size {len(combined) // 1024} KB.")
