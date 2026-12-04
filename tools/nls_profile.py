#!/usr/bin/env python3
"""Reference for the NLS Codec v1 file. The samples are pcm_s24le.

A sample in the codec is a signed 32-bit value with the 24-bit sample
in the high bits. On disk those 24 bits are little-endian. The header
is 16 bytes and does not carry loudness, true peak, a layout name, or
the nonlineari alias.
"""

import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / "ffmpeg/libavcodec/nlscodec.h"

MAGIC = b"NLSC"
VERSION = 1
HEADER_SIZE = 16
SAMPLE_RATE = 48000
LAYOUTS = {
    1: ("mono", "FC"),
    2: ("stereo", "FL+FR"),
    3: ("3.0", "FL+FR+FC"),
    4: ("quad", "FL+FR+BL+BR"),
    5: ("5.0", "FL+FR+FC+BL+BR"),
    6: ("5.1", "FL+FR+FC+LFE+BL+BR"),
    7: ("6.1", "FL+FR+FC+LFE+BC+SL+SR"),
    8: ("7.1", "FL+FR+FC+LFE+BL+BR+SL+SR"),
}


def c_define(name):
    text = HEADER.read_text()
    match = re.search(rf"#define\s+{name}\s+(\d+)", text)
    if not match:
        raise SystemExit(f"{HEADER} has no {name}")
    return int(match.group(1))


def pack_header(channels):
    if channels not in LAYOUTS:
        raise ValueError(f"channel count {channels} is outside the Gravity profile")
    return struct.pack("<4sBBHII", MAGIC, VERSION, channels, 0, SAMPLE_RATE, 0)


def parse_header(blob):
    if len(blob) < HEADER_SIZE:
        raise ValueError("header is shorter than 16 bytes")
    magic, version, channels, reserved0, rate, reserved1 = struct.unpack(
        "<4sBBHII", blob[:HEADER_SIZE]
    )
    if magic != MAGIC:
        raise ValueError("magic is not NLSC")
    if version != VERSION:
        raise ValueError(f"version {version} is not 1")
    if channels not in LAYOUTS:
        raise ValueError(f"channel count {channels} is outside the Gravity profile")
    if reserved0 != 0 or reserved1 != 0:
        raise ValueError("reserved fields are not zero")
    if rate != SAMPLE_RATE:
        raise ValueError(f"sample rate {rate} is not 48000")
    return {"channels": channels, "layout": LAYOUTS[channels][0], "rate": rate}


def s32_to_le24(sample):
    value = sample >> 8
    if value < -8388608 or value > 8388607:
        raise ValueError("sample does not fit in 24 bits")
    return value.to_bytes(3, "little", signed=True)


def le24_to_s32(raw):
    if len(raw) != 3:
        raise ValueError("a sample is 3 bytes")
    return int.from_bytes(raw, "little", signed=True) << 8


def pack_samples(samples):
    return b"".join(s32_to_le24(sample) for sample in samples)


def unpack_samples(blob):
    if len(blob) % 3:
        raise ValueError("sample bytes are not a multiple of 3")
    return [le24_to_s32(blob[i : i + 3]) for i in range(0, len(blob), 3)]


def check():
    assert c_define("NLS_VERSION") == VERSION
    assert c_define("NLS_HEADER_SIZE") == HEADER_SIZE
    assert c_define("NLS_SAMPLE_RATE") == SAMPLE_RATE
    assert c_define("NLS_MIN_CHANNELS") == 1
    assert c_define("NLS_MAX_CHANNELS") == 8
    assert c_define("NLS_BYTES_PER_SAMPLE") == 3
    text = HEADER.read_text()
    assert 'MKTAG(\'N\', \'L\', \'S\', \'C\')' in text

    header = pack_header(2)
    assert len(header) == 16
    assert header == bytes.fromhex("4e4c5343 01 02 0000 80bb0000 00000000")
    parsed = parse_header(header)
    assert parsed == {"channels": 2, "layout": "stereo", "rate": 48000}

    for count, (name, _order) in LAYOUTS.items():
        assert parse_header(pack_header(count))["layout"] == name

    endpoints = (
        0,
        256,
        -256,
        8388607 << 8,
        (-8388608) << 8,
    )
    assert unpack_samples(pack_samples(endpoints)) == list(endpoints)

    stereo = pack_samples((256, -256, 512, -512))
    assert stereo.hex() == "010000ffffff020000feffff"
    assert unpack_samples(stereo) == [256, -256, 512, -512]

    for bad in (b"", b"NLSC", b"WAVErestofheader!!", pack_header(2)[:15]):
        try:
            parse_header(bad)
        except ValueError:
            pass
        else:
            raise SystemExit(f"accepted a bad header {bad!r}")
    try:
        pack_header(9)
    except ValueError:
        pass
    else:
        raise SystemExit("accepted 9 channels")
    print("nls profile v1 checks passed")


if __name__ == "__main__":
    try:
        check()
    except Exception as exc:
        print(f"nls profile check failed: {exc}", file=sys.stderr)
        raise SystemExit(1)
