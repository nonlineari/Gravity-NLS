# Gravity-NLS

NLS Codec is a named profile and a shared player identity. Its samples are ordinary professional PCM, the same information model WAV and AIFF already use.

Short name `nls`. Long name `NLS Codec`. The file extension is `.nls`.

## What the audio is

The essence is interleaved little-endian 24-bit PCM at 48 kHz, 1 to 8 channels, lossless. In an ffmpeg tree that is `AV_SAMPLE_FMT_S32` with the sample in the high 24 bits, written with a 24-bit store. Version 1 has no transform, prediction, entropy coding, or perceptual model. A mix engineer treats one second of it as the same numbers as a 24-bit, 48 kHz WAVE file.

MP3 is a different class: a lossy codec with its own bitstream. WAV and AIFF are the comparison. Both are wrappers around linear PCM. NLS Codec v1 sits with them: a short header, then the samples.

## Where it sits in the common model

Working audio already shares one information model:

- Sample: signed integer PCM, bit depth, sample rate, interleave.
- Channels: a named layout. WAV’s extensible channel mask, AIFF’s channel count, and the film labels FL, FR, FC, LFE, BL, BR, SL, SR, BC are that model. Gravity’s eight layouts are a closed subset.
- Loudness: EBU R128 / ITU-R BS.1770, often stored beside the audio.
- File identity: a container that says how to read the essence.

NLS Codec uses the sample and the channel layout. Programme-wide gain (peak −1 dBFS, or loudness −23 LUFS) is applied before the file is written. Version 1 does not store integrated loudness, true peak, the layout name, or the nonlineari alias. Those live in `<media>.gravity.json` and in the per-channel WAVs plus `mix.wav`. A BWF file is the thicker metadata model.

## What is specific to Gravity-NLS

1. A closed profile. Only 48 kHz, only 24-bit little-endian, only the eight Gravity layouts. A file that probes as `NLSC` is already that profile.
2. One codec identity that ffmpeg, GStreamer (`avdemux_nls` / `avdec_nls`), Sushi, and VLC share, because they link `libavcodec.so.63`. ffmpeg has no runtime codec-plugin ABI, so this lands as a codec id compiled into a rebuilt ffmpeg package. Gravity’s JSON label `NLS Codec` and the handler `NLS Codec (nonlineari)` are that id. The alias stays in the sidecar.
3. A private probe. Native WAV and AIFF demuxers will not hand this file to the new codec id. The `NLSC` magic is what typefind selects.

## What already plays

The split stems and `mix.wav` under `.gravity/` are the professional interchange. Any current ffmpeg, GStreamer, Sushi, VLC, or DAW plays them as `pcm_s24le`. The `.nls` file is those samples interleaved into one labeled file. Stock players open it after the rebuilt libavcodec is installed.

## File

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 4 | magic `NLSC` |
| 4 | 1 | version `1` |
| 5 | 1 | channels, 1 through 8 |
| 6 | 2 | reserved, zero |
| 8 | 4 | sample rate `48000`, little-endian |
| 12 | 4 | reserved, zero |
| 16 |  | interleaved pcm_s24le |

| Channels | ffmpeg name | Order |
| --- | --- | --- |
| 1 | mono | FC |
| 2 | stereo | FL FR |
| 3 | 3.0 | FL FR FC |
| 4 | quad | FL FR BL BR |
| 5 | 5.0 | FL FR FC BL BR |
| 6 | 5.1 | FL FR FC LFE BL BR |
| 7 | 6.1 | FL FR FC LFE BC SL SR |
| 8 | 7.1 | FL FR FC LFE BL BR SL SR |

`tools/nls_profile.py` checks this header and the high-24-bit store.

## Rebuild

The drop-in is for FFmpeg n9.0.2, the tree behind the installed package `ffmpeg` 2:9.0.2 (`libavcodec.so.63`). `AV_CODEC_ID_NLS` is appended after `AV_CODEC_ID_APPLE_APAC`, which is the last audio id in that release, and before the subtitle block. The descriptor is inserted in that same id order.

```sh
python3 scripts/apply-ffmpeg.py /path/to/ffmpeg-n9.0.2
```

The script copies `nlscodec.h`, `nlscodec.c`, and `nlsformat.c`, then registers the codec id, the descriptor, the 24-bit sample size, the `extern` lines, and the Makefile objects. Configure that tree afterwards. `configure` discovers `ff_nls_encoder`, `ff_nls_decoder`, `ff_nls_demuxer`, and `ff_nls_muxer` from the `extern` lines and enables them. The Makefile lines compile `nlscodec.o` and `nlsformat.o`.

This repository does not configure, build, or install system ffmpeg.

After that package is installed, `ffmpeg -codecs` lists `nls`, and the same library serves gst-libav, Sushi’s `Gtk.MediaFile` path, and VLC’s avcodec plugin.

## License

`ffmpeg/libavcodec/` and `ffmpeg/libavformat/` are LGPL-2.1-or-later so they can be built into those libraries. The rest of this repository is MIT. See `LICENSE`.
