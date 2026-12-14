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

## Three classes

Version 2 is the encoder/decoder for three of our own classes. The sample rate is a floating value in every class, stored as little-endian binary32. Speaker count stays 1 to 8.

The parse field is 2084 channels. 2048 of them are the vertices of the dimension-11 hypercube. The last 36 bytes are the `::nls` transport. 36/6 = 6, so each axis of this run’s tesseract carries 6 bytes. The tesseract here is the six-dimensional square: 64 vertices and 192 edges. A line has one degree of freedom. Every lattice starts at the blockcode pattern `AB.2:4.P&B.F1`. The first tesseract edge goes from `[0,0,0,0,0,0]` to `[1,0,0,0,0,0]`, and the pattern becomes `AABB.2:4.P&B.F1`.

The C parser’s gradient is only `+1` or `-1`, one axis at a time. Parse order is last in, first out: the newest gradient is the first one popped, and the vertex steps back with it.

| Dimension | Lattice | Vertices | Edges |
|---|---|---:|---:|
| 1 | line | 2 | 1 |
| 2 | square | 4 | 4 |
| 3 | hypercube | 8 | 12 |
| 4 | hypercube | 16 | 32 |
| 5 | hypercube | 32 | 80 |
| 6 | tesseract | 64 | 192 |
| 7 | hypercube | 128 | 448 |
| 8 | hypercube | 256 | 1024 |
| 9 | hypercube | 512 | 2304 |
| 10 | hypercube | 1024 | 5120 |
| 11 | hypercube | 2048 | 11264 |

| Class | Role | What the payload is |
|---|---|---|
| lossy | the smaller class | closed-loop residual, one signed byte per sample, quantum in the header |
| lossless | bit-exact delta | first-order residual at the narrowest width that still matches the samples |
| nonloss | the third class | the interleaved 24-bit samples themselves |

Version 1 remains nonloss at 48000. A version 2 file is one catalog object. The chain’s four numbers are duration/600, size in MB/500, bitrate in Mbit/s / 10, and picture aspect 1 for audio with no picture. The `::nls` transport is those 36 bytes. Channel-split WAVs are not written.

`make -C avfoundation` runs that encoder and decoder. On macOS the same directory builds `NLSCodec.component`, an `adec` and an `aenc` of subtype `NLSC`, and `NLSAudioFile` reads and writes an `AVAudioPCMBuffer`. This host has no macOS SDK, so the component is not linked here.

## APR12

APR12 plays a palette GIF and a sibling NLS Codec file on one clock. The codename is APR12.

The picture is `name.gif`. GIF89a carries the frame sequence, the centisecond hold on each frame, and the Netscape loop extension. It has no sample clock and no codec slot. The mp4-to-GIF path writes that palette picture and leaves the audio encoder out, because the GIF has nowhere to put programme audio.

The soundtrack is `name.nls`, the elementary file that already sits beside `name.mp4`. Sixteen bytes of `NLSC`, then interleaved little-endian 24-bit PCM at 48 kHz. `apr12_name_pair` names `stem.gif` and `stem.nls` from the programme path. `apr12_keep_soundtrack` copies that file beside the GIF when the GIF lives in another directory. The GIF bytes stay the picture.

The shared clock is the NLS sample rate. A hold of one centisecond is 480 samples. `apr12_start` sets the picture and the soundtrack to sample 0. Comment blocks and application blocks stay in the GIF grammar. A sub-block is at most 255 bytes, and those bytes are not samples. `apr12_stash` returns without writing, so an `NLSC` sequence in a comment or an application block is never the soundtrack.

`make -C apr12` runs the player checks. `apr12/apr12_play.py` starts the picture and the sibling `.nls` in one mpv process. Gravity Switcher’s APR12 tab execs that script. A GIF is not rewritten.

Gravity Serve converts NLSC on `POST /api/nlsc`. WAV, AIFF, FLAC, and the other audio files become the 16-byte `NLSC` file. An `.nls` file becomes 24-bit 48 kHz WAV.

The encoder and decoder are drawn in [docs/nlsc.html](docs/nlsc.html): prepare, the version-1 24-bit store, the container, and the portable version-2 classes.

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
