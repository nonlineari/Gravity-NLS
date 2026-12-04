#!/usr/bin/env python3
"""Copy NLS Codec into an FFmpeg n9.0.2 source tree and register it.

The tree must still have AV_CODEC_ID_APPLE_APAC as the last audio id,
which is the n9.0.2 enum. The script refuses a tree whose audio enum
already continues past that id. Running it again is a no-op for the
patches and refreshes the three source files from this repo.

Usage:
    python3 scripts/apply-ffmpeg.py /path/to/ffmpeg
"""

import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = (
    "libavcodec/nlscodec.h",
    "libavcodec/nlscodec.c",
    "libavformat/nlsformat.c",
)


def die(message):
    print(f"apply-ffmpeg: {message}", file=sys.stderr)
    raise SystemExit(1)


def insert_once(path, needle, anchor, replacement, label):
    text = path.read_text()
    if needle in text:
        print(f"kept {label}")
        return
    if anchor not in text:
        die(f"{path} has no n9.0.2 anchor for {label}")
    path.write_text(text.replace(anchor, replacement, 1))
    print(f"patched {label}")


def copy_sources(tree):
    for rel in SOURCES:
        src = ROOT / "ffmpeg" / rel
        dst = tree / rel
        if not src.is_file():
            die(f"missing repo source {src}")
        dst.parent.mkdir(parents=True, exist_ok=True)
        if dst.is_file() and dst.read_bytes() == src.read_bytes():
            print(f"kept {rel}")
            continue
        shutil.copy2(src, dst)
        print(f"copied {rel}")


def patch_tree(tree):
    codec_id = tree / "libavcodec/codec_id.h"
    anchor = "    AV_CODEC_ID_APPLE_APAC,\n\n    /* subtitle codecs */\n"
    replacement = (
        "    AV_CODEC_ID_APPLE_APAC,\n"
        "    AV_CODEC_ID_NLS,\n"
        "\n"
        "    /* subtitle codecs */\n"
    )
    insert_once(codec_id, "AV_CODEC_ID_NLS", anchor, replacement, "codec_id.h")

    desc = tree / "libavcodec/codec_desc.c"
    anchor = (
        "        .id        = AV_CODEC_ID_APPLE_APAC,\n"
        "        .type      = AVMEDIA_TYPE_AUDIO,\n"
        "        .name      = \"apple_apac\",\n"
        "        .long_name = NULL_IF_CONFIG_SMALL(\"Apple Positional Audio Codec\"),\n"
        "        .props     = AV_CODEC_PROP_LOSSY,\n"
        "    },\n"
        "\n"
        "    /* subtitle codecs */\n"
    )
    replacement = (
        "        .id        = AV_CODEC_ID_APPLE_APAC,\n"
        "        .type      = AVMEDIA_TYPE_AUDIO,\n"
        "        .name      = \"apple_apac\",\n"
        "        .long_name = NULL_IF_CONFIG_SMALL(\"Apple Positional Audio Codec\"),\n"
        "        .props     = AV_CODEC_PROP_LOSSY,\n"
        "    },\n"
        "    {\n"
        "        .id        = AV_CODEC_ID_NLS,\n"
        "        .type      = AVMEDIA_TYPE_AUDIO,\n"
        "        .name      = \"nls\",\n"
        "        .long_name = NULL_IF_CONFIG_SMALL(\"NLS Codec\"),\n"
        "        .props     = AV_CODEC_PROP_INTRA_ONLY | AV_CODEC_PROP_LOSSLESS,\n"
        "    },\n"
        "\n"
        "    /* subtitle codecs */\n"
    )
    insert_once(desc, "AV_CODEC_ID_NLS", anchor, replacement, "codec_desc.c")

    utils = tree / "libavcodec/utils.c"
    anchor = (
        "    case AV_CODEC_ID_PCM_U24BE:\n"
        "    case AV_CODEC_ID_PCM_U24LE:\n"
        "        return 24;\n"
    )
    replacement = (
        "    case AV_CODEC_ID_PCM_U24BE:\n"
        "    case AV_CODEC_ID_PCM_U24LE:\n"
        "    case AV_CODEC_ID_NLS:\n"
        "        return 24;\n"
    )
    insert_once(utils, "AV_CODEC_ID_NLS", anchor, replacement, "utils.c")

    codecs = tree / "libavcodec/allcodecs.c"
    anchor = (
        "extern const FFCodec ff_nellymoser_decoder;\n"
        "extern const FFCodec ff_on2avc_decoder;\n"
    )
    replacement = (
        "extern const FFCodec ff_nellymoser_decoder;\n"
        "extern const FFCodec ff_nls_encoder;\n"
        "extern const FFCodec ff_nls_decoder;\n"
        "extern const FFCodec ff_on2avc_decoder;\n"
    )
    insert_once(codecs, "ff_nls_encoder", anchor, replacement, "allcodecs.c")

    codec_mk = tree / "libavcodec/Makefile"
    anchor = "OBJS-$(CONFIG_NELLYMOSER_ENCODER)      += nellymoserenc.o nellymoser.o\n"
    replacement = (
        anchor
        + "OBJS-$(CONFIG_NLS_DECODER)             += nlscodec.o\n"
        + "OBJS-$(CONFIG_NLS_ENCODER)             += nlscodec.o\n"
    )
    insert_once(codec_mk, "CONFIG_NLS_DECODER", anchor, replacement, "libavcodec/Makefile")

    formats = tree / "libavformat/allformats.c"
    anchor = (
        "extern const FFInputFormat  ff_nistsphere_demuxer;\n"
        "extern const FFInputFormat  ff_nsp_demuxer;\n"
    )
    replacement = (
        "extern const FFInputFormat  ff_nistsphere_demuxer;\n"
        "extern const FFInputFormat  ff_nls_demuxer;\n"
        "extern const FFOutputFormat ff_nls_muxer;\n"
        "extern const FFInputFormat  ff_nsp_demuxer;\n"
    )
    insert_once(formats, "ff_nls_demuxer", anchor, replacement, "allformats.c")

    format_mk = tree / "libavformat/Makefile"
    anchor = "OBJS-$(CONFIG_NISTSPHERE_DEMUXER)        += nistspheredec.o pcm.o\n"
    replacement = (
        anchor
        + "OBJS-$(CONFIG_NLS_DEMUXER)              += nlsformat.o pcm.o\n"
        + "OBJS-$(CONFIG_NLS_MUXER)                += nlsformat.o rawenc.o\n"
    )
    insert_once(format_mk, "CONFIG_NLS_DEMUXER", anchor, replacement, "libavformat/Makefile")


def main(argv):
    if len(argv) != 2:
        die("usage: apply-ffmpeg.py /path/to/ffmpeg-n9.0.2")
    tree = Path(argv[1]).resolve()
    if not (tree / "libavcodec/codec_id.h").is_file():
        die(f"{tree} is not an FFmpeg source tree")
    copy_sources(tree)
    patch_tree(tree)
    print(f"NLS Codec is registered in {tree}")
    print("Configure and build that tree. This script does not install ffmpeg.")


if __name__ == "__main__":
    main(sys.argv)
