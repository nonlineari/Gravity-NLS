/*
 * NLS Codec
 * Copyright (c) 2026 nonlineari
 *
 * Lossless interleaved little-endian 24-bit PCM at 48000 Hz.
 * In this tree the sample is AV_SAMPLE_FMT_S32 with the value in the
 * high 24 bits, stored with a 24-bit write. One second matches a
 * 24-bit 48 kHz WAVE file of the same channel layout.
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

#include "config.h"
#include "config_components.h"

#include "libavutil/attributes.h"
#include "libavutil/intreadwrite.h"
#include "avcodec.h"
#include "codec_internal.h"
#include "decode.h"
#include "encode.h"
#include "nlscodec.h"

#if CONFIG_NLS_ENCODER || CONFIG_NLS_DECODER
static int nls_prepare(AVCodecContext *avctx)
{
    int channels, ret;

    if (avctx->sample_rate && avctx->sample_rate != NLS_SAMPLE_RATE) {
        av_log(avctx, AV_LOG_ERROR, "NLS Codec is %d Hz\n", NLS_SAMPLE_RATE);
        return AVERROR(EINVAL);
    }
    avctx->sample_rate = NLS_SAMPLE_RATE;

    channels = avctx->ch_layout.nb_channels;
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS) {
        av_log(avctx, AV_LOG_ERROR,
               "NLS Codec accepts %d to %d channels\n",
               NLS_MIN_CHANNELS, NLS_MAX_CHANNELS);
        return AVERROR(EINVAL);
    }
    if (!ff_nls_layout_is_profile(&avctx->ch_layout)) {
        av_log(avctx, AV_LOG_ERROR,
               "NLS Codec layout must be mono, stereo, 3.0, quad, 5.0, 5.1, 6.1, or 7.1\n");
        return AVERROR(EINVAL);
    }
    if (avctx->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) {
        ret = ff_nls_layout_for_channels(channels, &avctx->ch_layout);
        if (ret < 0)
            return ret;
    }

    avctx->sample_fmt = AV_SAMPLE_FMT_S32;
    avctx->bits_per_coded_sample = 24;
    avctx->bits_per_raw_sample = 24;
    avctx->block_align = channels * NLS_BYTES_PER_SAMPLE;
    if (!avctx->block_align ||
        avctx->sample_rate > INT_MAX / (avctx->block_align * 8))
        return AVERROR(EINVAL);
    avctx->bit_rate = (int64_t)avctx->block_align * 8 * avctx->sample_rate;
    return 0;
}
#endif

#if CONFIG_NLS_ENCODER
static av_cold int nls_encode_init(AVCodecContext *avctx)
{
    return nls_prepare(avctx);
}

static int nls_encode_frame(AVCodecContext *avctx, AVPacket *avpkt,
                            const AVFrame *frame, int *got_packet_ptr)
{
    int channels = avctx->ch_layout.nb_channels;
    int nb, i, ret;
    const int32_t *src;
    uint8_t *dst;

    if (!frame)
        return 0;
    nb = frame->nb_samples * channels;
    if (nb < 0 || channels <= 0 || nb > INT_MAX / NLS_BYTES_PER_SAMPLE)
        return AVERROR(EINVAL);

    ret = ff_get_encode_buffer(avctx, avpkt, nb * NLS_BYTES_PER_SAMPLE, 0);
    if (ret < 0)
        return ret;

    src = (const int32_t *)frame->data[0];
    dst = avpkt->data;
    for (i = 0; i < nb; i++) {
        /* High 24 bits of S32, little-endian on the wire. */
        AV_WL24(dst, (uint32_t)(src[i] >> 8));
        dst += NLS_BYTES_PER_SAMPLE;
    }

    *got_packet_ptr = 1;
    return 0;
}

const FFCodec ff_nls_encoder = {
    .p.name         = "nls",
    CODEC_LONG_NAME("NLS Codec"),
    .p.type         = AVMEDIA_TYPE_AUDIO,
    .p.id           = AV_CODEC_ID_NLS,
    .p.capabilities = AV_CODEC_CAP_DR1 | AV_CODEC_CAP_VARIABLE_FRAME_SIZE |
                      AV_CODEC_CAP_ENCODER_REORDERED_OPAQUE,
    .init           = nls_encode_init,
    FF_CODEC_ENCODE_CB(nls_encode_frame),
    CODEC_SAMPLEFMTS(AV_SAMPLE_FMT_S32),
    CODEC_SAMPLERATES(NLS_SAMPLE_RATE),
    CODEC_CH_LAYOUTS(AV_CHANNEL_LAYOUT_MONO,
                     AV_CHANNEL_LAYOUT_STEREO,
                     AV_CHANNEL_LAYOUT_SURROUND,
                     AV_CHANNEL_LAYOUT_QUAD,
                     AV_CHANNEL_LAYOUT_5POINT0_BACK,
                     AV_CHANNEL_LAYOUT_5POINT1_BACK,
                     AV_CHANNEL_LAYOUT_6POINT1,
                     AV_CHANNEL_LAYOUT_7POINT1),
};
#endif

#if CONFIG_NLS_DECODER
static av_cold int nls_decode_init(AVCodecContext *avctx)
{
    return nls_prepare(avctx);
}

static int nls_decode_frame(AVCodecContext *avctx, AVFrame *frame,
                            int *got_frame_ptr, AVPacket *avpkt)
{
    const uint8_t *src = avpkt->data;
    int buf_size = avpkt->size;
    int channels = avctx->ch_layout.nb_channels;
    int sample_size, n, i, ret;
    int32_t *dst;

    *got_frame_ptr = 0;
    if (buf_size <= 0)
        return 0;
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS)
        return AVERROR(EINVAL);

    sample_size = channels * NLS_BYTES_PER_SAMPLE;
    if (buf_size < sample_size)
        return AVERROR_INVALIDDATA;
    buf_size -= buf_size % sample_size;
    n = buf_size / NLS_BYTES_PER_SAMPLE;

    frame->nb_samples = n / channels;
    ret = ff_get_buffer(avctx, frame, 0);
    if (ret < 0)
        return ret;

    dst = (int32_t *)frame->data[0];
    for (i = 0; i < n; i++) {
        uint32_t u = AV_RL24(src);
        src += NLS_BYTES_PER_SAMPLE;
        /* Sign lands in bit 31. The low 8 bits stay zero. */
        dst[i] = (int32_t)(u << 8);
    }

    *got_frame_ptr = 1;
    return buf_size;
}

const FFCodec ff_nls_decoder = {
    .p.name         = "nls",
    CODEC_LONG_NAME("NLS Codec"),
    .p.type         = AVMEDIA_TYPE_AUDIO,
    .p.id           = AV_CODEC_ID_NLS,
    .p.capabilities = AV_CODEC_CAP_DR1,
    .init           = nls_decode_init,
    FF_CODEC_DECODE_CB(nls_decode_frame),
    CODEC_SAMPLEFMTS(AV_SAMPLE_FMT_S32),
    CODEC_SAMPLERATES(NLS_SAMPLE_RATE),
    CODEC_CH_LAYOUTS(AV_CHANNEL_LAYOUT_MONO,
                     AV_CHANNEL_LAYOUT_STEREO,
                     AV_CHANNEL_LAYOUT_SURROUND,
                     AV_CHANNEL_LAYOUT_QUAD,
                     AV_CHANNEL_LAYOUT_5POINT0_BACK,
                     AV_CHANNEL_LAYOUT_5POINT1_BACK,
                     AV_CHANNEL_LAYOUT_6POINT1,
                     AV_CHANNEL_LAYOUT_7POINT1),
};
#endif
