/*
 * NLS Codec profile shared by the codec and the .nls container.
 * Copyright (c) 2026 nonlineari
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#ifndef AVCODEC_NLSCODEC_H
#define AVCODEC_NLSCODEC_H

#include "libavutil/channel_layout.h"
#include "libavutil/common.h"
#include "libavutil/error.h"

/* Closed profile. Version 1 stores none of the Gravity sidecar:
 * loudness, true peak, layout name, or the nonlineari alias. */
#define NLS_MAGIC            MKTAG('N', 'L', 'S', 'C')
#define NLS_VERSION          1
#define NLS_HEADER_SIZE      16
#define NLS_SAMPLE_RATE      48000
#define NLS_MIN_CHANNELS     1
#define NLS_MAX_CHANNELS     8
#define NLS_BYTES_PER_SAMPLE 3

/* Index is channel count minus one.
 * mono FC, stereo FL FR, 3.0, quad, 5.0, 5.1, 6.1, 7.1. */
static inline const AVChannelLayout *ff_nls_channel_layouts(void)
{
    static const AVChannelLayout layouts[NLS_MAX_CHANNELS] = {
        AV_CHANNEL_LAYOUT_MONO,
        AV_CHANNEL_LAYOUT_STEREO,
        AV_CHANNEL_LAYOUT_SURROUND,
        AV_CHANNEL_LAYOUT_QUAD,
        AV_CHANNEL_LAYOUT_5POINT0_BACK,
        AV_CHANNEL_LAYOUT_5POINT1_BACK,
        AV_CHANNEL_LAYOUT_6POINT1,
        AV_CHANNEL_LAYOUT_7POINT1,
    };
    return layouts;
}

static inline int ff_nls_layout_for_channels(int channels, AVChannelLayout *dst)
{
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS)
        return AVERROR(EINVAL);
    return av_channel_layout_copy(dst, &ff_nls_channel_layouts()[channels - 1]);
}

/* Unspecified order with a legal count is the profile for that count.
 * A named layout must be the Gravity layout for that count. */
static inline int ff_nls_layout_is_profile(const AVChannelLayout *layout)
{
    AVChannelLayout canon;
    int cmp, ret;

    if (!layout ||
        layout->nb_channels < NLS_MIN_CHANNELS ||
        layout->nb_channels > NLS_MAX_CHANNELS)
        return 0;
    if (layout->order == AV_CHANNEL_ORDER_UNSPEC)
        return 1;

    ret = ff_nls_layout_for_channels(layout->nb_channels, &canon);
    if (ret < 0)
        return 0;
    cmp = av_channel_layout_compare(layout, &canon);
    av_channel_layout_uninit(&canon);
    return cmp == 0;
}

#endif /* AVCODEC_NLSCODEC_H */
