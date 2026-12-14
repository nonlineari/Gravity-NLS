/* Gravity channel layouts as Core Audio layouts.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT

   Compiled on macOS. The numeric tags live in nls_bytes.h and are
   checked against this SDK.
*/

#ifndef NLS_APPLE_LAYOUT_H
#define NLS_APPLE_LAYOUT_H

#include <CoreAudio/CoreAudioTypes.h>
#include <stdint.h>

/* Byte count of the Gravity layout, or 0 when channels is outside 1..8. */
UInt32 nls_channel_layout_size(int channels);

/* dst may be NULL to query the size through *io_size.
   Returns 0, or -1 when channels is illegal or the buffer is short.
   A short buffer still receives the required size in *io_size. */
int nls_fill_channel_layout(int channels, AudioChannelLayout *dst, UInt32 *io_size);

/* 1 when layout is the Gravity layout for this channel count. */
int nls_layout_is_profile(const AudioChannelLayout *layout, int channels);

/* Writes the channel count when layout is one of the eight Gravity layouts.
   Returns 0, or -1 when it is not. */
int nls_layout_profile_channels(const AudioChannelLayout *layout, int *channels);

/* codec_format selects the NLSC payload. Otherwise packed signed 24-bit
   little-endian linear PCM. channels outside 1..8 yields a zeroed ASBD. */
AudioStreamBasicDescription nls_profile_asbd(int codec_format, int channels);

#endif /* NLS_APPLE_LAYOUT_H */
