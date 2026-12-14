#!/usr/bin/env python3
"""APR12 player. Starts the picture and the NLSC sibling together.

The GIF or MP4 stays the picture. The soundtrack is the .nls file.
Playback decodes that elementary file for the player process and does
not write the samples back into the picture.
"""

import signal
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

LAYOUTS = {
    1: "mono",
    2: "stereo",
    3: "3.0",
    4: "quad",
    5: "5.0",
    6: "5.1",
    7: "6.1",
    8: "7.1",
}


def parse_header(blob):
    if len(blob) < 16:
        raise ValueError("header is shorter than 16 bytes")
    magic, version, channels, reserved0, rate, reserved1 = struct.unpack("<4sBBHII", blob[:16])
    if magic != b"NLSC":
        raise ValueError("magic is not NLSC")
    if version != 1 or channels not in LAYOUTS or reserved0 or reserved1 or rate != 48000:
        raise ValueError("header is outside the 48 kHz profile")
    return channels


def sibling_nls(picture: Path) -> Path:
    return picture.with_suffix(".nls")


def picture_for(nls: Path):
    gif = nls.with_suffix(".gif")
    if gif.is_file():
        return gif
    parent = nls.parent
    if parent.name.endswith(".mp4.gravity"):
        video = parent.parent / parent.name[: -len(".gravity")]
        if video.is_file():
            return video
    return None


def pair(arg: Path):
    if arg.suffix.lower() == ".nls":
        nls = arg
        picture = picture_for(nls)
    elif arg.suffix.lower() == ".gif":
        picture = arg
        nls = sibling_nls(arg)
    elif arg.suffix.lower() in {".mp4", ".mkv", ".webm", ".mov"}:
        picture = arg
        nls = sibling_nls(arg)
        if not nls.is_file():
            gravity = arg.parent / (arg.name + ".gravity") / "mix.nls"
            if gravity.is_file():
                nls = gravity
    else:
        raise ValueError("path is a .gif, a video, or an .nls file")
    if not nls.is_file():
        raise ValueError(f"soundtrack not found: {nls}")
    return picture, nls


def gif_loops(picture: Path) -> bool:
    if picture is None or picture.suffix.lower() != ".gif":
        return False
    try:
        blob = picture.read_bytes()
    except OSError:
        return False
    mark = blob.find(b"NETSCAPE2.0")
    if mark < 0 or mark + 14 >= len(blob):
        return False
    # sub-block: 03 01 loop_lo loop_hi. Count 0 is forever.
    data = blob[mark + 11:mark + 16]
    return len(data) >= 5 and data[0] == 3 and data[1] == 1 and data[2] == 0 and data[3] == 0


def has_audio(picture: Path) -> bool:
    try:
        out = subprocess.check_output(
            [
                "ffprobe", "-v", "error", "-select_streams", "a",
                "-show_entries", "stream=index", "-of", "csv=p=0", str(picture),
            ],
            text=True,
        )
    except (OSError, subprocess.CalledProcessError):
        return False
    return bool(out.strip())


def write_wav(nls: Path, wav: Path, channels: int) -> None:
    payload = nls.stat().st_size - 16
    block = channels * 3
    if payload < block or payload % block:
        raise ValueError("sample bytes are not a multiple of the frame")
    if payload > 0xFFFFFFFF - 36:
        raise ValueError("soundtrack is larger than a WAV playback buffer")
    header = struct.pack(
        "<4sI4s4sIHHIIHH4sI",
        b"RIFF", 36 + payload, b"WAVE",
        b"fmt ", 16, 1, channels, 48000, 48000 * block, block, 24,
        b"data", payload,
    )
    with nls.open("rb") as src, wav.open("wb") as dst:
        src.seek(16)
        dst.write(header)
        while True:
            chunk = src.read(1024 * 1024)
            if not chunk:
                break
            dst.write(chunk)


def play(picture, nls: Path, channels: int) -> int:
    with tempfile.TemporaryDirectory(prefix="apr12-") as tmp:
        wav = Path(tmp) / "soundtrack.wav"
        write_wav(nls, wav, channels)
        if picture is None:
            cmd = ["mpv", "--title=APR12", "--no-terminal", "--really-quiet", "--no-video", str(wav)]
        else:
            cmd = [
                "mpv", "--force-window=yes", "--title=APR12",
                "--no-terminal", "--really-quiet",
                f"--audio-file={wav}",
            ]
            if gif_loops(picture):
                cmd.append("--loop-file=inf")
            if has_audio(picture):
                cmd.append("--aid=2")
            cmd.append(str(picture))
        proc = subprocess.Popen(cmd)

        def stop(_signum, _frame):
            proc.terminate()

        signal.signal(signal.SIGTERM, stop)
        signal.signal(signal.SIGINT, stop)
        return proc.wait()


def main(argv):
    if len(argv) != 2:
        print("usage: apr12_play.py <picture.gif | picture.mp4 | soundtrack.nls>", file=sys.stderr)
        return 2
    try:
        picture, nls = pair(Path(argv[1]).expanduser())
        header = nls.read_bytes()[:16]
        channels = parse_header(header)
    except (OSError, ValueError) as exc:
        print(str(exc), file=sys.stderr)
        return 1
    shown = str(picture) if picture is not None else "(audio)"
    print(f"APR12 {shown} + {nls} {LAYOUTS[channels]} 48000")
    try:
        code = play(picture, nls, channels)
    except (OSError, ValueError) as exc:
        print(str(exc), file=sys.stderr)
        return 1
    return 0 if code == 0 else code


if __name__ == "__main__":
    sys.exit(main(sys.argv))
