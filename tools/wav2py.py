#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The Pybricks Authors

"""
Converts WAV files into a Python module for speaker.play_file().

Each input file becomes one bytes constant named after the file
(lachen.wav -> LACHEN, "t-rex roar.wav" -> T_REX_ROAR). The sound is
converted to mono at the requested sample rate and stored as IMA-ADPCM
(default, about 4x smaller than 16-bit) or as 8-bit PCM.

Example:

    python wav2py.py lachen.wav bruellen.wav -o sounds.py
    python wav2py.py *.wav --wav-out /Volumes/EV3     # files for the SD card

    # in your program:
    from sounds import LACHEN
    hub.speaker.play_file(LACHEN)
"""

import argparse
import math
import re
import struct
import wave
from pathlib import Path

BLOCK_ALIGN = 256
SAMPLES_PER_BLOCK = (BLOCK_ALIGN - 4) * 2 + 1

STEPS = [
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767,
]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8] * 2


def read_mono(path):
    """Returns (rate, samples as floats in -1..1), channels mixed down."""
    with wave.open(str(path), "rb") as w:
        channels, width, rate = w.getnchannels(), w.getsampwidth(), w.getframerate()
        raw = w.readframes(w.getnframes())
    if width == 1:
        values = [(b - 128) / 128 for b in raw]
    elif width == 2:
        values = [v / 32768 for (v,) in struct.iter_unpack("<h", raw)]
    elif width == 3:
        values = [int.from_bytes(raw[i : i + 3], "little", signed=True) / 8388608 for i in range(0, len(raw), 3)]
    elif width == 4:
        values = [v / 2147483648 for (v,) in struct.iter_unpack("<i", raw)]
    else:
        raise SystemExit(f"{path}: unsupported sample width {width}")
    mono = [sum(values[i : i + channels]) / channels for i in range(0, len(values), channels)]
    return rate, mono


def resample(samples, src_rate, dst_rate):
    """Linear interpolation resampling."""
    if src_rate == dst_rate or not samples:
        return samples
    n = int(len(samples) * dst_rate / src_rate)
    out = []
    for i in range(n):
        x = i * src_rate / dst_rate
        j = int(x)
        frac = x - j
        a = samples[j]
        b = samples[j + 1] if j + 1 < len(samples) else a
        out.append(a + (b - a) * frac)
    return out


def normalize(samples, peak=0.97):
    """Scales the samples so the loudest one reaches `peak` of full scale."""
    current = max((abs(v) for v in samples), default=0)
    if current < 1e-6:
        return samples
    gain = peak / current
    return [v * gain for v in samples]


def compress(samples, rate, max_gain=4.0, target=0.9):
    """Makes quiet parts louder, like a radio compressor.

    A peak envelope follower (5 ms attack, 100 ms release) sets a gain that
    brings the envelope to `target`, limited to `max_gain` so background
    noise is not boosted too much. The slow envelope keeps the gain constant
    within each waveform period, so the sound is not distorted. Short
    overshoots during the attack are clipped.
    """
    attack = math.exp(-1 / (0.005 * rate))
    release = math.exp(-1 / (0.1 * rate))
    env = 0.0
    out = []
    for v in samples:
        a = abs(v)
        coeff = attack if a > env else release
        env = coeff * env + (1 - coeff) * a
        gain = min(max_gain, target / env) if env > 1e-6 else max_gain
        out.append(max(-1.0, min(1.0, v * gain)))
    return out


def maximize(samples, rate, max_gain=8.0):
    """Makes the sound as loud as possible, accepting audible distortion.

    Fast envelope follower (instant attack, 50 ms release) with up to
    `max_gain` and a soft limiter (tanh) that saturates loud parts.
    """
    release = math.exp(-1 / (0.05 * rate))
    env = 0.0
    out = []
    for v in samples:
        a = abs(v)
        env = a if a > env else release * env + (1 - release) * a
        gain = min(max_gain, 0.9 / env) if env > 1e-4 else max_gain
        out.append(math.tanh(v * gain))
    return out


def to_int16(samples):
    return [max(-32768, min(32767, int(round(s * 32767)))) for s in samples]


def encode_adpcm(pcm):
    """Encodes int16 samples as mono IMA-ADPCM blocks (WAV layout)."""
    out = bytearray()
    # Start with a step size that matches the first change in the signal, so
    # loud sounds don't lose their beginning while the step size adapts.
    first_diff = abs(pcm[1] - pcm[0]) if len(pcm) > 1 else 0
    index = min(range(89), key=lambda i: abs(STEPS[i] - first_diff))
    for start in range(0, len(pcm), SAMPLES_PER_BLOCK):
        block = pcm[start : start + SAMPLES_PER_BLOCK]
        pred = block[0]
        out += struct.pack("<hBB", pred, index, 0)
        nibbles = []
        for target in block[1:]:
            step = STEPS[index]
            diff = target - pred
            nib = 0
            if diff < 0:
                nib = 8
                diff = -diff
            delta = step >> 3
            if diff >= step:
                nib |= 4
                diff -= step
                delta += step
            if diff >= step >> 1:
                nib |= 2
                diff -= step >> 1
                delta += step >> 1
            if diff >= step >> 2:
                nib |= 1
                delta += step >> 2
            pred = max(-32768, min(32767, pred - delta if nib & 8 else pred + delta))
            index = max(0, min(88, index + INDEX[nib]))
            nibbles.append(nib)
        if len(nibbles) % 2:
            nibbles.append(0)
        out += bytes(nibbles[i] | (nibbles[i + 1] << 4) for i in range(0, len(nibbles), 2))
    return bytes(out)


def make_wav(rate, samples, adpcm):
    pcm = to_int16(samples)
    if adpcm:
        data = encode_adpcm(pcm)
        byte_rate = rate * BLOCK_ALIGN // SAMPLES_PER_BLOCK
        fmt = struct.pack("<HHIIHHHH", 0x11, 1, rate, byte_rate, BLOCK_ALIGN, 4, 2, SAMPLES_PER_BLOCK)
    else:
        data = bytes((v >> 8) + 128 for v in pcm)
        fmt = struct.pack("<HHIIHH", 1, 1, rate, rate, 1, 8)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt
    body += b"data" + struct.pack("<I", len(data)) + data + (b"\0" if len(data) % 2 else b"")
    return b"RIFF" + struct.pack("<I", len(body)) + body


def constant_name(path):
    name = re.sub(r"[^A-Za-z0-9]+", "_", Path(path).stem).strip("_").upper()
    return name if name and not name[0].isdigit() else "SOUND_" + name


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="+", help="WAV files")
    out = parser.add_mutually_exclusive_group(required=True)
    out.add_argument("-o", "--output", help="Python module to write")
    out.add_argument("--wav-out", metavar="DIR", help="write prepared WAV files to DIR instead (e.g. for an SD card)")
    parser.add_argument("--rate", type=int, default=11025, help="sample rate in Hz, 8000 to 22050 (default 11025)")
    parser.add_argument("--no-adpcm", dest="adpcm", action="store_false", help="store 8-bit PCM instead of IMA-ADPCM")
    parser.add_argument("--no-normalize", dest="normalize", action="store_false", help="keep the original level instead of raising it to full scale")
    parser.add_argument("--loud", action="store_true", help="compress the sound so quiet parts get louder (good for speech)")
    parser.add_argument("--max", action="store_true", help="as loud as possible; distorts noticeably")
    args = parser.parse_args()

    if not 8000 <= args.rate <= 22050:
        parser.error("--rate must be between 8000 and 22050")

    if args.wav_out:
        Path(args.wav_out).mkdir(parents=True, exist_ok=True)
    lines = ["# Generated by wav2py.py. Use with hub.speaker.play_file(NAME).\n"]
    for path in args.files:
        rate, samples = read_mono(path)
        samples = resample(samples, rate, args.rate)
        if args.max:
            samples = maximize(samples, args.rate)
        elif args.loud:
            samples = compress(samples, args.rate)
        if args.normalize or args.loud or args.max:
            samples = normalize(samples)
        wav = make_wav(args.rate, samples, args.adpcm)
        if args.wav_out:
            target = Path(args.wav_out) / (Path(path).stem + ".wav")
            target.write_bytes(wav)
            print(f"{target}: {len(wav)} bytes")
            continue
        lines.append(f"\n{constant_name(path)} = {wav!r}\n")
        print(f"{path}: {len(wav)} bytes")
    if args.output:
        Path(args.output).write_text("".join(lines))


if __name__ == "__main__":
    main()
