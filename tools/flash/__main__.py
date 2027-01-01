# SPDX-License-Identifier: MIT
# Copyright (c) 2019-2024 The Pybricks Authors

"""Command line tool to flash firmware on a LEGO Powered Up device."""

import argcomplete
import argparse
import asyncio
import logging
import sys
import time

from argcomplete.completers import FilesCompleter
from os import path

from dfu import flash_dfu
from firmware import create_firmware_blob
from lwp3.bytecodes import HubKind
from ev3 import flash_ev3
from nxt.flash import flash_nxt
from lwp3.flash import HubNotFoundError, flash_ble
from serdev.connect import HUB_PIDS, get_serial_device
from serdev.pybricks import reboot_to_update_mode_pybricks
from serdev.spike import reboot_for_update_spike_prime

PROG_NAME = path.basename(sys.argv[0])


def main():
    """Runs the firmware flashing command line interface."""

    parser = argparse.ArgumentParser(
        prog=PROG_NAME,
        description="Flash firmware on a Pybricks compatible device.",
    )

    parser.add_argument(
        "-d", "--debug", action="store_true", help="enable debug logging"
    )

    parser.add_argument(
        "firmware",
        metavar="<firmware-file>",
        type=argparse.FileType(mode="rb"),
        help="the firmware .zip file or a raw .bin file",
    ).completer = FilesCompleter(allowednames=(".zip", ".bin"))

    parser.add_argument(
        "-n",
        "--name",
        metavar="<name>",
        type=str,
        help="a custom name for the hub. Also picks which hub to flash when "
        "several are attached and running Pybricks",
    )

    argcomplete.autocomplete(parser)
    args = parser.parse_args()

    logging.basicConfig(
        format="%(asctime)s: %(levelname)s: %(name)s: %(message)s",
        level=logging.DEBUG if args.debug else logging.WARNING,
    )

    print("Unpacking firmware.")
    hub_kind, firmwares = create_firmware_blob(args.firmware, args.name)

    # Reboot into update mode if present. The name picks which hub that is
    # when several are attached; a hub already in its bootloader is flashed
    # whatever it used to be called. Hubs without USB have no serial device.
    serial = get_serial_device(hub_kind, args.name) if hub_kind in HUB_PIDS else None

    if serial and hub_kind == HubKind.TECHNIC_SMALL:
        sys.exit("SPIKE Essential cannot reboot into update mode automatically.")

    if serial:
        print("Found serial device. Look for official Pybricks firmware.")
        did_reboot_pybricks = reboot_to_update_mode_pybricks(serial)
        if did_reboot_pybricks:
            print("Rebooted hub into update mode.")
        else:
            print("Looking for SPIKE Prime firmware instead.")
            if reboot_for_update_spike_prime(serial):
                print("Rebooted hub into update mode.")
                time.sleep(1.5)
            else:
                print("Could not reboot hub into update mode.")
                sys.exit(1)

    # We have a firmware and intended target. Find and flash it.
    if hub_kind in (HubKind.TECHNIC_SMALL, HubKind.TECHNIC_LARGE):
        if serial:
            time.sleep(1.5)
        flash_dfu(firmwares, hub_kind)
    elif hub_kind in [HubKind.BOOST, HubKind.CITY, HubKind.TECHNIC]:
        try:
            asyncio.run(flash_ble(firmwares, hub_kind))
        except HubNotFoundError as ex:
            sys.exit(str(ex))
    elif hub_kind == HubKind.NXT:
        if serial:
            # It takes a long time for samba to come up.
            time.sleep(16)
        flash_nxt(firmwares)
    elif hub_kind == HubKind.EV3:
        if serial:
            time.sleep(4)
        flash_ev3(firmwares)
    else:
        raise ValueError(f"unsupported hub kind: {hub_kind}")


if __name__ == "__main__":
    main()
