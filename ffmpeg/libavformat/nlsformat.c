/*
 * NLS Codec container
 * Copyright (c) 2026 nonlineari
 *
 * Sixteen-byte header, then interleaved pcm_s24le at 48000 Hz.
 * The NLSC magic is the probe. WAV and AIFF demuxers do not select
 * this codec id.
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

#include "libavutil/internal.h"
#include "libavutil/intreadwrite.h"
#include "avformat.h"
#include "demux.h"
#include "internal.h"
#include "mux.h"
#include "pcm.h"
#include "rawenc.h"
#include "../libavcodec/nlscodec.h"

static int nls_parse_header(const uint8_t *b, int size, int *channels)
{
    unsigned ch;

    if (size < NLS_HEADER_SIZE)
        return AVERROR(EAGAIN);
    if (AV_RL32(b) != NLS_MAGIC)
        return AVERROR_INVALIDDATA;
    if (b[4] != NLS_VERSION)
        return AVERROR_INVALIDDATA;
    ch = b[5];
    if (ch < NLS_MIN_CHANNELS || ch > NLS_MAX_CHANNELS)
        return AVERROR_INVALIDDATA;
    if (AV_RL16(b + 6) != 0 || AV_RL32(b + 8) != NLS_SAMPLE_RATE ||
        AV_RL32(b + 12) != 0)
        return AVERROR_INVALIDDATA;
    *channels = (int)ch;
    return 0;
}

#if CONFIG_NLS_DEMUXER
static int nls_probe(const AVProbeData *p)
{
    int channels, ret;

    if (p->buf_size < 4 || AV_RL32(p->buf) != NLS_MAGIC)
        return 0;
    ret = nls_parse_header(p->buf, p->buf_size, &channels);
    if (ret == AVERROR(EAGAIN))
        return AVPROBE_SCORE_MAX / 2;
    if (ret < 0)
        return 0;
    return AVPROBE_SCORE_MAX;
}

static int nls_read_header(AVFormatContext *s)
{
    AVIOContext *pb = s->pb;
    uint8_t hdr[NLS_HEADER_SIZE];
    AVStream *st;
    AVCodecParameters *par;
    int64_t file_size;
    int channels, ret;

    ret = avio_read(pb, hdr, NLS_HEADER_SIZE);
    if (ret < 0)
        return ret;
    if (ret < NLS_HEADER_SIZE)
        return AVERROR_INVALIDDATA;
    ret = nls_parse_header(hdr, NLS_HEADER_SIZE, &channels);
    if (ret < 0)
        return ret == AVERROR(EAGAIN) ? AVERROR_INVALIDDATA : ret;

    st = avformat_new_stream(s, NULL);
    if (!st)
        return AVERROR(ENOMEM);
    par = st->codecpar;
    par->codec_type = AVMEDIA_TYPE_AUDIO;
    par->codec_id = AV_CODEC_ID_NLS;
    par->sample_rate = NLS_SAMPLE_RATE;
    par->bits_per_coded_sample = 24;
    par->block_align = channels * NLS_BYTES_PER_SAMPLE;
    par->bit_rate = (int64_t)par->block_align * 8 * NLS_SAMPLE_RATE;
    ret = ff_nls_layout_for_channels(channels, &par->ch_layout);
    if (ret < 0)
        return ret;

    avpriv_set_pts_info(st, 64, 1, par->sample_rate);
    st->start_time = 0;

    file_size = avio_size(pb);
    if (file_size > NLS_HEADER_SIZE)
        st->duration = (file_size - NLS_HEADER_SIZE) / par->block_align;

    return 0;
}

const FFInputFormat ff_nls_demuxer = {
    .p.name         = "nls",
    .p.long_name    = NULL_IF_CONFIG_SMALL("NLS Codec"),
    .p.flags        = AVFMT_GENERIC_INDEX,
    .p.extensions   = "nls",
    .p.mime_type    = "audio/x-nls",
    .read_probe     = nls_probe,
    .read_header    = nls_read_header,
    .read_packet    = ff_pcm_read_packet,
    .read_seek      = ff_pcm_read_seek,
    .raw_codec_id   = AV_CODEC_ID_NLS,
};
#endif

#if CONFIG_NLS_MUXER
static int nls_write_header(AVFormatContext *s)
{
    AVIOContext *pb = s->pb;
    AVCodecParameters *par;
    int channels;

    if (s->nb_streams != 1 ||
        s->streams[0]->codecpar->codec_type != AVMEDIA_TYPE_AUDIO) {
        av_log(s, AV_LOG_ERROR, "NLS Codec writes one audio stream\n");
        return AVERROR(EINVAL);
    }
    par = s->streams[0]->codecpar;
    if (par->codec_id != AV_CODEC_ID_NLS) {
        av_log(s, AV_LOG_ERROR, "NLS Codec muxer requires codec id nls\n");
        return AVERROR(EINVAL);
    }
    if (par->sample_rate != NLS_SAMPLE_RATE) {
        av_log(s, AV_LOG_ERROR, "NLS Codec is %d Hz\n", NLS_SAMPLE_RATE);
        return AVERROR(EINVAL);
    }
    if (!ff_nls_layout_is_profile(&par->ch_layout)) {
        av_log(s, AV_LOG_ERROR,
               "NLS Codec layout must be mono, stereo, 3.0, quad, 5.0, 5.1, 6.1, or 7.1\n");
        return AVERROR(EINVAL);
    }
    channels = par->ch_layout.nb_channels;

    avio_write(pb, (const unsigned char *)"NLSC", 4);
    avio_w8(pb, NLS_VERSION);
    avio_w8(pb, channels);
    avio_wl16(pb, 0);
    avio_wl32(pb, NLS_SAMPLE_RATE);
    avio_wl32(pb, 0);
    return 0;
}

const FFOutputFormat ff_nls_muxer = {
    .p.name           = "nls",
    .p.long_name      = NULL_IF_CONFIG_SMALL("NLS Codec"),
    .p.mime_type      = "audio/x-nls",
    .p.extensions     = "nls",
    .p.audio_codec    = AV_CODEC_ID_NLS,
    .p.video_codec    = AV_CODEC_ID_NONE,
    .p.subtitle_codec = AV_CODEC_ID_NONE,
    .p.flags          = AVFMT_NOTIMESTAMPS,
    .flags_internal   = FF_OFMT_FLAG_MAX_ONE_OF_EACH,
    .write_header     = nls_write_header,
    .write_packet     = ff_raw_write_packet,
};
#endif
