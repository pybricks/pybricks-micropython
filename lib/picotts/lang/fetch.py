#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The Pybricks Authors

"""Downloads Pico TTS voice data (Apache-2.0) and verifies its checksum.

Usage: fetch.py <path/to/voice.bin> [...]

The files come from SVOX Pico as published at
https://github.com/naggety/picotts (pico/lang), pinned to one commit.
"""

import hashlib
import sys
import urllib.request
from pathlib import Path

COMMIT = "21089d223e177ba3cb7e385db8613a093dff74b5"
URL = "https://raw.githubusercontent.com/naggety/picotts/" + COMMIT + "/pico/lang/{}"

SHA256 = {
    "de-DE_ta.bin": "df292826754713d5efb6c95d60582c17753e95856b4c735c3150db722b2c218a",
    "de-DE_gl0_sg.bin": "39147b816d08bbbe64b23797804cf691a761ab73a7689ca9e2b6f87ace722654",
    "en-GB_ta.bin": "57998f6423236dea25cd572a73b13f371e64155840e31b571eba7fca0b521b7e",
    "en-GB_kh0_sg.bin": "8f9f5d13a920a9f3371517178d42ce89b835f1e587760c2db280beb593c388fa",
}


def fetch(path: Path) -> None:
    name = path.name
    if name not in SHA256:
        sys.exit(f"unknown voice file: {name}")
    if path.exists() and hashlib.sha256(path.read_bytes()).hexdigest() == SHA256[name]:
        return
    print(f"Downloading {name}")
    data = urllib.request.urlopen(URL.format(name)).read()
    digest = hashlib.sha256(data).hexdigest()
    if digest != SHA256[name]:
        sys.exit(f"checksum mismatch for {name}: {digest}")
    path.write_bytes(data)


if __name__ == "__main__":
    for arg in sys.argv[1:]:
        fetch(Path(arg))
