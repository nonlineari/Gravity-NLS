/* NLS Codec v1 byte profile.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT
*/

#include "nls_bytes.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static void nls_write_u16le(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void nls_write_u32le(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint16_t nls_read_u16le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t nls_read_u32le(const uint8_t *p)
{
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
}

static void nls_write_s24le(uint8_t *dst, uint32_t low24)
{
    dst[0] = (uint8_t)low24;
    dst[1] = (uint8_t)(low24 >> 8);
    dst[2] = (uint8_t)(low24 >> 16);
}

static int32_t nls_s24_from_f32(float sample)
{
    double scaled = (double)sample * 8388608.0;
    if (scaled != scaled)
        return 0;
    if (!(scaled < 8388607.5))
        return 8388607;
    if (scaled <= -8388608.5)
        return -8388608;
    if (scaled >= 0.0)
        return (int32_t)(scaled + 0.5);
    return (int32_t)(scaled - 0.5);
}

static float nls_f32_from_s24(uint32_t low24)
{
    int32_t sample = (int32_t)low24;
    if (low24 & 0x800000u)
        sample |= (int32_t)~0xFFFFFFu;
    return (float)((double)sample / 8388608.0);
}

static float nls_read_f32le(const uint8_t *p)
{
    uint32_t bits = nls_read_u32le(p);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static void nls_write_f32le(uint8_t *p, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    nls_write_u32le(p, bits);
}

static int nls_rate_ok(float rate)
{
    return isfinite(rate) && rate >= NLS_RATE_MIN && rate <= NLS_RATE_MAX;
}

static int nls_quantum_ok(float quantum)
{
    return isfinite(quantum) && quantum > 0.0f;
}

int nls_pack_header(int channels, uint8_t out[NLS_HEADER_SIZE])
{
    if (!out || channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS)
        return -1;
    out[0] = 'N';
    out[1] = 'L';
    out[2] = 'S';
    out[3] = 'C';
    out[4] = NLS_VERSION;
    out[5] = (uint8_t)channels;
    nls_write_u16le(out + 6, 0);
    nls_write_u32le(out + 8, NLS_SAMPLE_RATE);
    nls_write_u32le(out + 12, 0);
    return 0;
}

int nls_header_span(int version)
{
    if (version == NLS_VERSION)
        return NLS_HEADER_SIZE;
    if (version == NLS_VERSION_FLOAT)
        return NLS_HEADER_V2_SIZE;
    return 0;
}

int nls_parse_bit_ok(unsigned parse_bit)
{
    return parse_bit <= NLS_PARSE_BITS;
}

_Static_assert(NLS_HYPERCUBE_VERTICES == (1u << NLS_HYPERCUBE_DIM), "11-cube vertices");
_Static_assert(NLS_PARSE_BITS == NLS_HYPERCUBE_VERTICES + NLS_TRANSPORT_BYTES, "2084");
_Static_assert(NLS_TRANSPORT_BYTES == NLS_TESSERACT_DIM * NLS_AXIS_BYTES, "36 bytes");
_Static_assert(NLS_TRANSPORT_BYTES / NLS_TESSERACT_DIM == NLS_AXIS_BYTES, "36/6");

int nls_lattice(int dimension, NLSLattice *out)
{
    if (!out || dimension < 1 || dimension > NLS_HYPERCUBE_DIM)
        return -1;
    out->dimension = dimension;
    if (dimension == 1)
        out->name = "line";
    else if (dimension == 2)
        out->name = "square";
    else if (dimension == NLS_TESSERACT_DIM)
        out->name = "tesseract";
    else
        out->name = "hypercube";
    out->vertices = 1u << dimension;
    out->edges = (unsigned)dimension * (1u << (dimension - 1));
    return 0;
}

const char *nls_lattice_origin_pattern(void)
{
    return NLS_PATTERN_ORIGIN;
}

int nls_parse_bit_place(unsigned parse_bit, int *is_transport,
                        int *axis, int *byte_in_axis)
{
    unsigned offset;
    if (parse_bit < 1 || parse_bit > NLS_PARSE_BITS)
        return -1;
    if (parse_bit <= NLS_HYPERCUBE_VERTICES) {
        if (is_transport)
            *is_transport = 0;
        if (axis)
            *axis = -1;
        if (byte_in_axis)
            *byte_in_axis = -1;
        return 0;
    }
    offset = parse_bit - NLS_HYPERCUBE_VERTICES - 1u;
    if (is_transport)
        *is_transport = 1;
    if (axis)
        *axis = (int)(offset / NLS_AXIS_BYTES);
    if (byte_in_axis)
        *byte_in_axis = (int)(offset % NLS_AXIS_BYTES);
    return 0;
}

int nls_tesseract_step(const uint8_t from[NLS_TESSERACT_DIM], int axis,
                       uint8_t to[NLS_TESSERACT_DIM], const char **pattern)
{
    int i;
    int origin;
    if (!from || !to || axis < 0 || axis >= NLS_TESSERACT_DIM)
        return -1;
    for (i = 0; i < NLS_TESSERACT_DIM; i++) {
        if (from[i] > 1)
            return -1;
        to[i] = from[i];
    }
    to[axis] = (uint8_t)(1u - from[axis]);
    if (!pattern)
        return 0;
    origin = 1;
    for (i = 0; i < NLS_TESSERACT_DIM; i++) {
        if (to[i] != 0)
            origin = 0;
    }
    if (origin)
        *pattern = NLS_PATTERN_ORIGIN;
    else if (to[0] == 1 && to[1] == 0 && to[2] == 0 &&
             to[3] == 0 && to[4] == 0 && to[5] == 0)
        *pattern = NLS_PATTERN_EDGE0;
    else
        *pattern = NULL;
    return 0;
}

_Static_assert(NLS_PARSER_DEPTH == 192, "tesseract edges");
_Static_assert(NLS_GRADIENT_PLUS == 1 && NLS_GRADIENT_MINUS == -1, "gradient");

void nls_parser_init(NLSParser *parser)
{
    if (!parser)
        return;
    memset(parser, 0, sizeof *parser);
}

int nls_parser_push(NLSParser *parser, int axis, int gradient)
{
    int next;
    if (!parser || axis < 0 || axis >= NLS_TESSERACT_DIM)
        return -1;
    if (gradient != NLS_GRADIENT_PLUS && gradient != NLS_GRADIENT_MINUS)
        return -1;
    if (parser->depth >= NLS_PARSER_DEPTH)
        return -1;
    next = (int)parser->vertex[axis] + gradient;
    if (next != 0 && next != 1)
        return -1;
    parser->axis[parser->depth] = axis;
    parser->gradient[parser->depth] = gradient;
    parser->depth++;
    parser->vertex[axis] = (uint8_t)next;
    return 0;
}

int nls_parser_pop(NLSParser *parser, int *axis, int *gradient)
{
    int stored_axis;
    int stored_gradient;
    int next;
    if (!parser || parser->depth <= 0)
        return -1;
    parser->depth--;
    stored_axis = parser->axis[parser->depth];
    stored_gradient = parser->gradient[parser->depth];
    next = (int)parser->vertex[stored_axis] - stored_gradient;
    if (next != 0 && next != 1) {
        parser->depth++;
        return -1;
    }
    parser->vertex[stored_axis] = (uint8_t)next;
    if (axis)
        *axis = stored_axis;
    if (gradient)
        *gradient = stored_gradient;
    return 0;
}

int nls_pack_header_v2(const NLSHeader *header, uint8_t *out)
{
    float quantum;
    int width;

    if (!header || !out)
        return -1;
    if (header->channels < NLS_MIN_CHANNELS || header->channels > NLS_MAX_CHANNELS)
        return -1;
    if (header->class_id < NLS_CLASS_LOSSY || header->class_id > NLS_CLASS_NONLOSS)
        return -1;
    if (!nls_rate_ok(header->sample_rate) || !nls_parse_bit_ok(header->parse_bit))
        return -1;
    width = 0;
    quantum = 0.0f;
    if (header->class_id == NLS_CLASS_LOSSLESS) {
        if (header->width < 1 || header->width > 4)
            return -1;
        width = header->width;
    } else if (header->class_id == NLS_CLASS_LOSSY) {
        quantum = header->quantum > 0.0f ? header->quantum : NLS_LOSSY_QUANTUM;
        if (!nls_quantum_ok(quantum))
            return -1;
    }
    out[0] = 'N';
    out[1] = 'L';
    out[2] = 'S';
    out[3] = 'C';
    out[4] = NLS_VERSION_FLOAT;
    out[5] = (uint8_t)header->channels;
    out[6] = (uint8_t)header->class_id;
    out[7] = (uint8_t)width;
    nls_write_f32le(out + 8, header->sample_rate);
    if (header->class_id == NLS_CLASS_LOSSY)
        nls_write_f32le(out + 12, quantum);
    else
        nls_write_u32le(out + 12, 0);
    nls_write_u16le(out + 16, (uint16_t)header->parse_bit);
    return 0;
}

int nls_parse_header(const uint8_t *data, size_t size, NLSHeader *out)
{
    uint16_t reserved0;
    uint32_t rate, reserved1;
    int channels;

    if (!data || !out || size < NLS_HEADER_SIZE)
        return -1;
    if (data[0] != 'N' || data[1] != 'L' || data[2] != 'S' || data[3] != 'C')
        return -1;
    channels = data[5];
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS)
        return -1;
    out->channels = channels;
    out->width = 0;
    out->quantum = 0.0f;
    out->parse_bit = 0;
    if (data[4] == NLS_VERSION) {
        reserved0 = nls_read_u16le(data + 6);
        rate = nls_read_u32le(data + 8);
        reserved1 = nls_read_u32le(data + 12);
        if (reserved0 != 0 || reserved1 != 0 || rate != NLS_SAMPLE_RATE)
            return -1;
        out->version = NLS_VERSION;
        out->class_id = NLS_CLASS_NONLOSS;
        out->sample_rate = (float)NLS_SAMPLE_RATE;
        return 0;
    }
    if (data[4] != NLS_VERSION_FLOAT || size < NLS_HEADER_V2_SIZE)
        return -1;
    out->parse_bit = nls_read_u16le(data + 16);
    if (!nls_parse_bit_ok(out->parse_bit))
        return -1;
    out->version = NLS_VERSION_FLOAT;
    out->class_id = data[6];
    out->width = data[7];
    out->sample_rate = nls_read_f32le(data + 8);
    if (!nls_rate_ok(out->sample_rate))
        return -1;
    if (out->class_id == NLS_CLASS_LOSSY) {
        out->quantum = nls_read_f32le(data + 12);
        if (out->width != 0 || !nls_quantum_ok(out->quantum))
            return -1;
        return 0;
    }
    if (nls_read_u32le(data + 12) != 0)
        return -1;
    if (out->class_id == NLS_CLASS_NONLOSS) {
        if (out->width != 0)
            return -1;
        return 0;
    }
    if (out->class_id == NLS_CLASS_LOSSLESS) {
        if (out->width < 1 || out->width > 4)
            return -1;
        return 0;
    }
    return -1;
}

int nls_frame_bytes(int channels)
{
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS)
        return 0;
    return channels * NLS_BYTES_PER_SAMPLE;
}

static const uint32_t nls_labels_mono[1] = { NLS_LABEL_CENTER };
static const uint32_t nls_labels_stereo[2] = { NLS_LABEL_LEFT, NLS_LABEL_RIGHT };
static const uint32_t nls_labels_30[3] = {
    NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_CENTER
};
static const uint32_t nls_labels_quad[4] = {
    NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_REAR_LEFT, NLS_LABEL_REAR_RIGHT
};
static const uint32_t nls_labels_50[5] = {
    NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_CENTER,
    NLS_LABEL_REAR_LEFT, NLS_LABEL_REAR_RIGHT
};
static const uint32_t nls_labels_51[6] = {
    NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_CENTER, NLS_LABEL_LFE,
    NLS_LABEL_REAR_LEFT, NLS_LABEL_REAR_RIGHT
};
static const uint32_t nls_labels_61[7] = {
    NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_CENTER, NLS_LABEL_LFE,
    NLS_LABEL_CENTER_SURROUND, NLS_LABEL_LEFT_SURROUND, NLS_LABEL_RIGHT_SURROUND
};
static const uint32_t nls_labels_71[8] = {
    NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_CENTER, NLS_LABEL_LFE,
    NLS_LABEL_REAR_LEFT, NLS_LABEL_REAR_RIGHT,
    NLS_LABEL_LEFT_SURROUND, NLS_LABEL_RIGHT_SURROUND
};

static const NLSLayout nls_layouts[NLS_MAX_CHANNELS] = {
    { 1, "mono",   NLS_TAG_MONO,             nls_labels_mono,   1 },
    { 2, "stereo", NLS_TAG_STEREO,           nls_labels_stereo, 2 },
    { 3, "3.0",    NLS_TAG_MPEG_3_0_A,       nls_labels_30,     3 },
    { 4, "quad",   NLS_TAG_USE_DESCRIPTIONS, nls_labels_quad,   4 },
    { 5, "5.0",    NLS_TAG_WAVE_5_0_B,       nls_labels_50,     5 },
    { 6, "5.1",    NLS_TAG_WAVE_5_1_B,       nls_labels_51,     6 },
    { 7, "6.1",    NLS_TAG_USE_DESCRIPTIONS, nls_labels_61,     7 },
    { 8, "7.1",    NLS_TAG_WAVE_7_1,         nls_labels_71,     8 },
};

const NLSLayout *nls_layout_for_channels(int channels)
{
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS)
        return NULL;
    return &nls_layouts[channels - 1];
}

int nls_stock_tags(const uint32_t **tags, int *count)
{
    static const uint32_t stock[] = {
        NLS_TAG_MONO,
        NLS_TAG_STEREO,
        NLS_TAG_MPEG_3_0_A,
        NLS_TAG_WAVE_5_0_B,
        NLS_TAG_WAVE_5_1_B,
        NLS_TAG_WAVE_7_1,
    };
    if (tags)
        *tags = stock;
    if (count)
        *count = (int)(sizeof stock / sizeof stock[0]);
    return 0;
}

void nls_s32_to_s24le(const int32_t *src, uint8_t *dst, size_t count)
{
    size_t i;
    for (i = 0; i < count; i++) {
        /* Logical shift keeps the high 24 bits, including the sign bit. */
        uint32_t low24 = (uint32_t)src[i] >> 8;
        nls_write_s24le(dst, low24);
        dst += NLS_BYTES_PER_SAMPLE;
    }
}

void nls_s24le_to_s32(const uint8_t *src, int32_t *dst, size_t count)
{
    size_t i;
    for (i = 0; i < count; i++) {
        uint32_t low24 = (uint32_t)src[0]
            | ((uint32_t)src[1] << 8)
            | ((uint32_t)src[2] << 16);
        if (low24 & 0x800000u)
            low24 |= 0xFF000000u;
        dst[i] = (int32_t)(low24 << 8);
        src += NLS_BYTES_PER_SAMPLE;
    }
}

void nls_f32_to_s24le(const float *src, uint8_t *dst, size_t count)
{
    size_t i;
    for (i = 0; i < count; i++) {
        nls_write_s24le(dst, (uint32_t)nls_s24_from_f32(src[i]));
        dst += NLS_BYTES_PER_SAMPLE;
    }
}

void nls_s24le_to_f32(const uint8_t *src, float *dst, size_t count)
{
    size_t i;
    for (i = 0; i < count; i++) {
        uint32_t low24 = (uint32_t)src[0]
            | ((uint32_t)src[1] << 8)
            | ((uint32_t)src[2] << 16);
        dst[i] = nls_f32_from_s24(low24);
        src += NLS_BYTES_PER_SAMPLE;
    }
}

void nls_f32_planar_to_s24le(const float *const *planes, int channels,
                             size_t frames, uint8_t *dst)
{
    size_t frame;
    int ch;
    for (frame = 0; frame < frames; frame++) {
        for (ch = 0; ch < channels; ch++) {
            nls_write_s24le(dst, (uint32_t)nls_s24_from_f32(planes[ch][frame]));
            dst += NLS_BYTES_PER_SAMPLE;
        }
    }
}

void nls_s24le_to_f32_planar(const uint8_t *src, float *const *planes,
                             int channels, size_t frames)
{
    size_t frame;
    int ch;
    for (frame = 0; frame < frames; frame++) {
        for (ch = 0; ch < channels; ch++) {
            uint32_t low24 = (uint32_t)src[0]
                | ((uint32_t)src[1] << 8)
                | ((uint32_t)src[2] << 16);
            planes[ch][frame] = nls_f32_from_s24(low24);
            src += NLS_BYTES_PER_SAMPLE;
        }
    }
}

int nls_payload_frame_bytes(const NLSHeader *header)
{
    if (!header || header->channels < NLS_MIN_CHANNELS ||
        header->channels > NLS_MAX_CHANNELS)
        return 0;
    if (header->version == NLS_VERSION || header->class_id == NLS_CLASS_NONLOSS)
        return header->channels * NLS_BYTES_PER_SAMPLE;
    if (header->class_id == NLS_CLASS_LOSSY)
        return header->channels;
    if (header->class_id == NLS_CLASS_LOSSLESS &&
        header->width >= 1 && header->width <= 4)
        return header->channels * header->width;
    return 0;
}

const char *nls_class_name(int class_id)
{
    if (class_id == NLS_CLASS_LOSSY)
        return "lossy";
    if (class_id == NLS_CLASS_LOSSLESS)
        return "lossless";
    if (class_id == NLS_CLASS_NONLOSS)
        return "nonloss";
    return NULL;
}

static int32_t nls_load_s24(int32_t high24)
{
    uint32_t low24 = (uint32_t)high24 >> 8;
    if (low24 & 0x800000u)
        low24 |= 0xFF000000u;
    return (int32_t)low24;
}

static int32_t nls_store_s24(int32_t sample)
{
    return (int32_t)((uint32_t)sample << 8);
}

static void nls_write_signed(uint8_t *dst, int width, int32_t value)
{
    uint32_t bits = (uint32_t)value;
    int i;
    for (i = 0; i < width; i++)
        dst[i] = (uint8_t)(bits >> (8 * i));
}

static int32_t nls_read_signed(const uint8_t *src, int width)
{
    uint32_t bits = 0;
    int i;
    for (i = 0; i < width; i++)
        bits |= (uint32_t)src[i] << (8 * i);
    if (width < 4 && (bits & (1u << (width * 8 - 1))))
        bits |= ~((1u << (width * 8)) - 1u);
    return (int32_t)bits;
}

static int32_t nls_round_s24(double sample)
{
    if (sample != sample)
        return 0;
    if (!(sample < 8388607.5))
        return 8388607;
    if (sample <= -8388608.5)
        return -8388608;
    if (sample >= 0.0)
        return (int32_t)(sample + 0.5);
    return (int32_t)(sample - 0.5);
}

static int nls_quantize(double residual, float quantum)
{
    double scaled = residual / (double)quantum;
    int q;
    if (scaled != scaled)
        return 0;
    if (scaled >= 0.0)
        q = (int)(scaled + 0.5);
    else
        q = (int)(scaled - 0.5);
    if (q > 127)
        return 127;
    if (q < -128)
        return -128;
    return q;
}

int nls_coder_init(NLSCoder *coder, const NLSHeader *header)
{
    if (!coder || !header || nls_payload_frame_bytes(header) == 0)
        return -1;
    memset(coder, 0, sizeof *coder);
    coder->channels = header->channels;
    coder->class_id = header->class_id;
    coder->width = header->class_id == NLS_CLASS_LOSSLESS ? header->width : 0;
    coder->quantum = header->class_id == NLS_CLASS_LOSSY ? header->quantum : 0.0f;
    return 0;
}

void nls_coder_reset(NLSCoder *coder)
{
    int i;
    if (!coder)
        return;
    for (i = 0; i < NLS_MAX_CHANNELS; i++) {
        coder->pred_i[i] = 0;
        coder->pred_f[i] = 0.0;
    }
}

int nls_coder_encode_frame(NLSCoder *coder, const int32_t *s32, uint8_t *dst)
{
    int ch;
    if (!coder || !s32 || !dst)
        return -1;
    for (ch = 0; ch < coder->channels; ch++) {
        int32_t sample = nls_load_s24(s32[ch]);
        if (coder->class_id == NLS_CLASS_NONLOSS) {
            nls_write_s24le(dst, (uint32_t)sample);
            dst += NLS_BYTES_PER_SAMPLE;
        } else if (coder->class_id == NLS_CLASS_LOSSLESS) {
            int32_t residual = sample - coder->pred_i[ch];
            nls_write_signed(dst, coder->width, residual);
            coder->pred_i[ch] = sample;
            dst += coder->width;
        } else if (coder->class_id == NLS_CLASS_LOSSY) {
            int q = nls_quantize((double)sample - coder->pred_f[ch], coder->quantum);
            coder->pred_f[ch] += (double)q * (double)coder->quantum;
            *dst++ = (uint8_t)(int8_t)q;
        } else {
            return -1;
        }
    }
    return 0;
}

int nls_coder_decode_frame(NLSCoder *coder, const uint8_t *src, int32_t *s32)
{
    int ch;
    if (!coder || !src || !s32)
        return -1;
    for (ch = 0; ch < coder->channels; ch++) {
        int32_t sample;
        if (coder->class_id == NLS_CLASS_NONLOSS) {
            uint32_t low24 = (uint32_t)src[0]
                | ((uint32_t)src[1] << 8)
                | ((uint32_t)src[2] << 16);
            if (low24 & 0x800000u)
                low24 |= 0xFF000000u;
            sample = (int32_t)low24;
            src += NLS_BYTES_PER_SAMPLE;
        } else if (coder->class_id == NLS_CLASS_LOSSLESS) {
            int32_t residual = nls_read_signed(src, coder->width);
            sample = coder->pred_i[ch] + residual;
            coder->pred_i[ch] = sample;
            src += coder->width;
        } else if (coder->class_id == NLS_CLASS_LOSSY) {
            int q = (int8_t)src[0];
            coder->pred_f[ch] += (double)q * (double)coder->quantum;
            sample = nls_round_s24(coder->pred_f[ch]);
            src += 1;
        } else {
            return -1;
        }
        s32[ch] = nls_store_s24(sample);
    }
    return 0;
}

static int nls_lossless_width(const int32_t *s32, int channels, size_t frames)
{
    int32_t pred[NLS_MAX_CHANNELS];
    int32_t max_abs = 0;
    size_t frame;
    int ch;
    memset(pred, 0, sizeof pred);
    for (frame = 0; frame < frames; frame++) {
        for (ch = 0; ch < channels; ch++) {
            int32_t sample = nls_load_s24(s32[frame * (size_t)channels + (size_t)ch]);
            int32_t residual = sample - pred[ch];
            int32_t magnitude = residual < 0 ? -residual : residual;
            pred[ch] = sample;
            if (magnitude > max_abs)
                max_abs = magnitude;
        }
    }
    if (max_abs <= 127)
        return 1;
    if (max_abs <= 32767)
        return 2;
    if (max_abs <= 8388607)
        return 3;
    return 4;
}

int nls_file_encode(int class_id, int channels, float sample_rate, float quantum,
                    unsigned parse_bit, const int32_t *s32, size_t frames,
                    uint8_t **out, size_t *out_size)
{
    NLSHeader header;
    NLSCoder coder;
    size_t frame_bytes, bytes, frame;
    uint8_t *file;

    if (!s32 || !out || !out_size || frames == 0)
        return -1;
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS)
        return -1;
    if (frames > SIZE_MAX / (size_t)channels)
        return -1;
    memset(&header, 0, sizeof header);
    header.version = NLS_VERSION_FLOAT;
    header.channels = channels;
    header.class_id = class_id;
    header.sample_rate = sample_rate;
    header.parse_bit = parse_bit;
    if (class_id == NLS_CLASS_LOSSY)
        header.quantum = quantum > 0.0f ? quantum : NLS_LOSSY_QUANTUM;
    if (class_id == NLS_CLASS_LOSSLESS)
        header.width = nls_lossless_width(s32, channels, frames);
    if (nls_pack_header_v2(&header, (uint8_t[NLS_HEADER_V2_SIZE]){0}) != 0)
        return -1;
    if (nls_coder_init(&coder, &header) != 0)
        return -1;
    frame_bytes = (size_t)nls_payload_frame_bytes(&header);
    if (frame_bytes == 0 || frames > (SIZE_MAX - NLS_HEADER_V2_SIZE) / frame_bytes)
        return -1;
    bytes = (size_t)nls_header_span(header.version) + frames * frame_bytes;
    file = malloc(bytes);
    if (!file)
        return -1;
    if (nls_pack_header_v2(&header, file) != 0) {
        free(file);
        return -1;
    }
    for (frame = 0; frame < frames; frame++) {
        if (nls_coder_encode_frame(&coder, s32 + frame * (size_t)channels,
                                   file + (size_t)nls_header_span(header.version) + frame * frame_bytes) != 0) {
            free(file);
            return -1;
        }
    }
    *out = file;
    *out_size = bytes;
    return 0;
}

int nls_file_decode(const uint8_t *data, size_t size, NLSHeader *header,
                    int32_t **s32, size_t *frames)
{
    NLSHeader parsed;
    NLSCoder coder;
    size_t payload, frame_bytes, count, frame;
    int32_t *pcm;

    if (!data || !header || !s32 || !frames)
        return -1;
    if (nls_parse_header(data, size, &parsed) != 0)
        return -1;
    frame_bytes = (size_t)nls_payload_frame_bytes(&parsed);
    payload = size - (size_t)nls_header_span(parsed.version);
    if (frame_bytes == 0 || payload % frame_bytes)
        return -1;
    count = payload / frame_bytes;
    if (nls_coder_init(&coder, &parsed) != 0)
        return -1;
    pcm = malloc((count == 0 ? 1 : count) * (size_t)parsed.channels * sizeof *pcm);
    if (!pcm)
        return -1;
    for (frame = 0; frame < count; frame++) {
        if (nls_coder_decode_frame(&coder,
                                   data + (size_t)nls_header_span(parsed.version) + frame * frame_bytes,
                                   pcm + frame * (size_t)parsed.channels) != 0) {
            free(pcm);
            return -1;
        }
    }
    *header = parsed;
    *s32 = pcm;
    *frames = count;
    return 0;
}

static double nls_round4(double value)
{
    double sign = value < 0.0 ? -1.0 : 1.0;
    double scaled = fabs(value) * 10000.0;
    double whole = floor(scaled);
    double frac = scaled - whole;
    double rounded;
    if (frac > 0.5)
        rounded = whole + 1.0;
    else if (frac < 0.5)
        rounded = whole;
    else
        rounded = fmod(whole, 2.0) == 0.0 ? whole : whole + 1.0;
    return sign * rounded / 10000.0;
}

int nls_catalog_vector(uint64_t file_bytes, uint64_t frames, float sample_rate,
                       double out[4])
{
    double duration, size_mb, bitrate;
    if (!out || !nls_rate_ok(sample_rate))
        return -1;
    duration = (double)frames / (double)sample_rate;
    if (duration < 0.001)
        duration = 0.001;
    size_mb = (double)file_bytes / (1024.0 * 1024.0);
    bitrate = duration > 0.0 ? (double)file_bytes * 8.0 / duration : 0.0;
    out[0] = nls_round4(fmin(duration / 600.0, 2.0));
    out[1] = nls_round4(fmin(size_mb / 500.0, 2.0));
    out[2] = nls_round4(fmin(bitrate / 1000000.0 / 10.0, 2.0));
    out[3] = 1.0;
    return 0;
}
