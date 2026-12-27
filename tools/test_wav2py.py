# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The Pybricks Authors

import importlib.util
import math
import struct
import subprocess
import sys
import wave
from pathlib import Path

TOOL = Path(__file__).with_name("wav2py.py")


def make_input(path, rate=44100, channels=2, seconds=0.5):
    with wave.open(str(path), "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        frames = bytearray()
        for i in range(int(rate * seconds)):
            v = int(16000 * math.sin(2 * math.pi * 440 * i / rate))
            frames += struct.pack("<h", v) * channels
        w.writeframes(bytes(frames))


def run_tool(tmp_path, *args):
    out = tmp_path / "sounds.py"
    subprocess.run([sys.executable, str(TOOL), *map(str, args), "-o", str(out)], check=True)
    spec = importlib.util.spec_from_file_location("sounds", out)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def parse_fmt(data):
    assert data[:4] == b"RIFF" and data[8:12] == b"WAVE"
    pos = 12
    fmt = None
    while pos + 8 <= len(data):
        cid, size = data[pos : pos + 4], struct.unpack("<I", data[pos + 4 : pos + 8])[0]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", data[pos + 8 : pos + 24])
        if cid == b"data":
            return fmt, data[pos + 8 : pos + 8 + size]
        pos += 8 + size + (size & 1)
    raise AssertionError("no data chunk")


def test_pcm8_mono_16k(tmp_path):
    src = tmp_path / "lachen.wav"
    make_input(src)
    mod = run_tool(tmp_path, src, "--rate", 16000, "--no-adpcm")
    fmt, data = parse_fmt(mod.LACHEN)
    tag, channels, rate, _, _, bits = fmt
    assert (tag, channels, rate, bits) == (1, 1, 16000, 8)
    assert len(data) == 8000  # 0.5 s at 16 kHz, 1 byte per sample


def test_adpcm_default_is_smaller(tmp_path):
    src = tmp_path / "lachen.wav"
    make_input(src)
    mod = run_tool(tmp_path, src, "--rate", 16000)
    fmt, data = parse_fmt(mod.LACHEN)
    tag, channels, rate, _, block_align, bits = fmt
    assert (tag, channels, rate, bits) == (0x11, 1, 16000, 4)
    assert block_align == 256
    pcm16_size = 8000 * 2
    assert len(data) <= pcm16_size / 3.5


def test_adpcm_decodes_back_to_tone(tmp_path):
    # Decode the first block with a reference IMA decoder and check that the
    # signal is close to the original 440 Hz tone.
    src = tmp_path / "ton.wav"
    make_input(src, rate=16000, channels=1)
    mod = run_tool(tmp_path, src, "--rate", 16000, "--no-normalize")
    _, data = parse_fmt(mod.TON)
    decoded = reference_ima_decode_block(data[:256])
    expected = [16000 * math.sin(2 * math.pi * 440 * i / 16000) for i in range(len(decoded))]
    err = max(abs(a - b) for a, b in zip(decoded, expected))
    assert len(decoded) == 505
    assert err < 2500


def test_constant_names(tmp_path):
    a = tmp_path / "lachen.wav"
    b = tmp_path / "t-rex roar.wav"
    make_input(a, seconds=0.1)
    make_input(b, seconds=0.1)
    mod = run_tool(tmp_path, a, b)
    assert len(mod.LACHEN) > 44
    assert len(mod.T_REX_ROAR) > 44


STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8] * 2


def reference_ima_decode_block(block):
    pred, index = struct.unpack("<hB", block[:3])
    out = [pred]
    for byte in block[4:]:
        for nib in (byte & 0xF, byte >> 4):
            step = STEPS[index]
            diff = step >> 3
            if nib & 4:
                diff += step
            if nib & 2:
                diff += step >> 1
            if nib & 1:
                diff += step >> 2
            pred = max(-32768, min(32767, pred - diff if nib & 8 else pred + diff))
            index = max(0, min(88, index + INDEX[nib]))
            out.append(pred)
    return out


def decoded_pcm8(data):
    return [b - 128 for b in data]


def test_normalize_by_default(tmp_path):
    # A quiet input (peak ~ -14 dBFS) is raised to near full scale.
    src = tmp_path / "leise.wav"
    with wave.open(str(src), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(16000)
        w.writeframes(b"".join(struct.pack("<h", int(6500 * math.sin(2 * math.pi * 440 * i / 16000))) for i in range(8000)))
    mod = run_tool(tmp_path, src, "--rate", 16000, "--no-adpcm")
    _, data = parse_fmt(mod.LEISE)
    assert max(abs(v) for v in decoded_pcm8(data)) >= 120


def test_no_normalize_keeps_level(tmp_path):
    src = tmp_path / "leise.wav"
    with wave.open(str(src), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(16000)
        w.writeframes(b"".join(struct.pack("<h", int(6500 * math.sin(2 * math.pi * 440 * i / 16000))) for i in range(8000)))
    mod = run_tool(tmp_path, src, "--rate", 16000, "--no-adpcm", "--no-normalize")
    _, data = parse_fmt(mod.LEISE)
    assert 20 <= max(abs(v) for v in decoded_pcm8(data)) <= 30


def test_loud_raises_average_level(tmp_path):
    # Speech-like signal: short loud bursts, mostly quiet. --loud must make
    # the quiet parts clearly louder while staying within full scale.
    src = tmp_path / "sprache.wav"
    frames = []
    for i in range(16000):
        amp = 30000 if (i // 800) % 8 == 0 else 3000
        frames.append(struct.pack("<h", int(amp * math.sin(2 * math.pi * 300 * i / 16000))))
    with wave.open(str(src), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(16000)
        w.writeframes(b"".join(frames))

    def quiet_level(mod):
        # RMS in the second half of each quiet section (after the release),
        # plus the overall peak.
        _, data = parse_fmt(mod.SPRACHE)
        v = decoded_pcm8(data)
        quiet = [x for i, x in enumerate(v) if (i // 800) % 8 >= 5]
        return (sum(x * x for x in quiet) / len(quiet)) ** 0.5, max(abs(x) for x in v)

    normal_quiet, _ = quiet_level(run_tool(tmp_path, src, "--rate", 16000, "--no-adpcm"))
    loud_quiet, loud_peak = quiet_level(run_tool(tmp_path, src, "--rate", 16000, "--no-adpcm", "--loud"))
    assert loud_quiet >= 3 * normal_quiet
    assert loud_peak <= 127


import pytest


@pytest.mark.parametrize("level", [3000, 29000])
def test_loud_does_not_distort_steady_tone(tmp_path, level):
    # A steady quiet tone must come out of --loud as a clean (louder) tone:
    # the gain may not follow the waveform itself. Compare against a fitted
    # pure sine of the same frequency; the residual must be small.
    rate, freq = 16000, 200
    src = tmp_path / "ton.wav"
    with wave.open(str(src), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(b"".join(struct.pack("<h", int(level * math.sin(2 * math.pi * freq * i / rate))) for i in range(rate)))
    mod = run_tool(tmp_path, src, "--rate", rate, "--no-adpcm", "--loud")
    _, data = parse_fmt(mod.TON)
    v = decoded_pcm8(data)[rate // 2 :]  # skip the attack phase
    s = [math.sin(2 * math.pi * freq * (i + rate // 2) / rate) for i in range(len(v))]
    amp = sum(a * b for a, b in zip(v, s)) / sum(b * b for b in s)
    residual = (sum((a - amp * b) ** 2 for a, b in zip(v, s)) / len(v)) ** 0.5
    assert residual / abs(amp) < 0.02


def test_max_is_louder_than_loud(tmp_path):
    # --max trades distortion for loudness: quiet parts end up louder than
    # with --loud.
    src = tmp_path / "sprache.wav"
    frames = []
    for i in range(16000):
        amp = 30000 if (i // 800) % 8 == 0 else 3000
        frames.append(struct.pack("<h", int(amp * math.sin(2 * math.pi * 300 * i / 16000))))
    with wave.open(str(src), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(16000)
        w.writeframes(b"".join(frames))

    def overall_rms(mod):
        _, data = parse_fmt(mod.SPRACHE)
        v = decoded_pcm8(data)
        return (sum(x * x for x in v) / len(v)) ** 0.5

    loud = overall_rms(run_tool(tmp_path, src, "--rate", 16000, "--no-adpcm", "--loud"))
    maximum = overall_rms(run_tool(tmp_path, src, "--rate", 16000, "--no-adpcm", "--max"))
    assert maximum >= 1.3 * loud


def test_wav_out_writes_files(tmp_path):
    # --wav-out writes prepared WAV files (for an SD card) instead of a module.
    a = tmp_path / "lachen.wav"
    b = tmp_path / "bruellen.wav"
    make_input(a, seconds=0.2)
    make_input(b, seconds=0.2)
    out = tmp_path / "karte"
    subprocess.run([sys.executable, str(TOOL), str(a), str(b), "--wav-out", str(out)], check=True)
    files = sorted(p.name for p in out.iterdir())
    assert files == ["bruellen.wav", "lachen.wav"]
    fmt, data = parse_fmt((out / "lachen.wav").read_bytes())
    tag, channels, rate, _, _, bits = fmt
    assert (tag, channels, rate, bits) == (0x11, 1, 11025, 4)
