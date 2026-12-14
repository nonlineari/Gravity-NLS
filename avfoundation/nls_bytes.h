/* NLS Codec v1 byte profile.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT

   The 16-byte header and the high-24 store match
   ffmpeg/libavcodec/nlscodec.c. Version 1 does not store loudness,
   true peak, the layout name, or the nonlineari alias.

   An S32 sample holds the 24-bit value in its high 24 bits. On disk
   those 24 bits are little-endian. Float samples use 1.0 as 0 dBFS.
*/

#ifndef NLS_BYTES_H
#define NLS_BYTES_H

#include <stddef.h>
#include <stdint.h>

#define NLS_VERSION          1
#define NLS_VERSION_FLOAT    2
#define NLS_HEADER_SIZE      16
#define NLS_SAMPLE_RATE      48000
#define NLS_MIN_CHANNELS     1
#define NLS_MAX_CHANNELS     8
#define NLS_BYTES_PER_SAMPLE 3
#define NLS_HEADER_V2_SIZE   18

/* 2084 = 2048 vertices of the dimension-11 hypercube, plus 36 bytes.
   The last 36 are the ::nls transport. 36/6 = 6, so each axis of the
   6-dimensional tesseract carries 6 bytes. A line has one degree of
   freedom. Speaker count stays 1..8. 0 names no parse-bit channel. */
#define NLS_HYPERCUBE_DIM      11
#define NLS_HYPERCUBE_VERTICES 2048
#define NLS_TESSERACT_DIM      6
#define NLS_TRANSPORT_BYTES    36
#define NLS_AXIS_BYTES         6
#define NLS_PARSE_BITS         (NLS_HYPERCUBE_VERTICES + NLS_TRANSPORT_BYTES)

#define NLS_PATTERN_ORIGIN "AB.2:4.P&B.F1"
#define NLS_PATTERN_EDGE0  "AABB.2:4.P&B.F1"

/* The parser gradient is only +1 or -1. Parse order is last in, first out.
   Depth is the tesseract's edge count, 192. */
#define NLS_GRADIENT_PLUS  1
#define NLS_GRADIENT_MINUS (-1)
#define NLS_PARSER_DEPTH   (NLS_TESSERACT_DIM * (1 << (NLS_TESSERACT_DIM - 1)))

/* Version 2 classes. nonloss is the third: the samples themselves.
   lossy and lossless are our own delta classes, not MP3 and not WAV. */
#define NLS_CLASS_LOSSY      0
#define NLS_CLASS_LOSSLESS   1
#define NLS_CLASS_NONLOSS    2
#define NLS_CLASS_COUNT      3

/* Floating sample rate, stored as little-endian binary32 on version 2. */
#define NLS_RATE_MIN         1.0f
#define NLS_RATE_MAX         384000.0f
#define NLS_LOSSY_QUANTUM    256.0f

/* Core Audio channel-layout tags. The low 16 bits are the channel count.
   Quad and 6.1 have no stock tag with Gravity's speaker order. */
#define NLS_TAG_USE_DESCRIPTIONS (((uint32_t)0 << 16) | 0)
#define NLS_TAG_MONO             (((uint32_t)100 << 16) | 1)
#define NLS_TAG_STEREO           (((uint32_t)101 << 16) | 2)
#define NLS_TAG_MPEG_3_0_A       (((uint32_t)113 << 16) | 3)
#define NLS_TAG_WAVE_5_0_B       (((uint32_t)186 << 16) | 5)
#define NLS_TAG_WAVE_5_1_B       (((uint32_t)187 << 16) | 6)
#define NLS_TAG_WAVE_7_1         (((uint32_t)189 << 16) | 8)

/* Core Audio channel labels, in Gravity order when a tag is not enough. */
#define NLS_LABEL_LEFT            1
#define NLS_LABEL_RIGHT           2
#define NLS_LABEL_CENTER          3
#define NLS_LABEL_LFE             4
#define NLS_LABEL_LEFT_SURROUND   5
#define NLS_LABEL_RIGHT_SURROUND  6
#define NLS_LABEL_CENTER_SURROUND 9
#define NLS_LABEL_REAR_LEFT       33
#define NLS_LABEL_REAR_RIGHT      34

typedef struct NLSHeader {
    int version;
    int channels;
    int class_id;
    float sample_rate;
    int width;
    float quantum;
    unsigned parse_bit;
} NLSHeader;

typedef struct NLSCoder {
    int channels;
    int class_id;
    int width;
    float quantum;
    int32_t pred_i[NLS_MAX_CHANNELS];
    double pred_f[NLS_MAX_CHANNELS];
} NLSCoder;

typedef struct NLSParser {
    int axis[NLS_PARSER_DEPTH];
    int gradient[NLS_PARSER_DEPTH];
    int depth;
    uint8_t vertex[NLS_TESSERACT_DIM];
} NLSParser;

typedef struct NLSLattice {
    int dimension;
    const char *name;
    unsigned vertices;
    unsigned edges;
} NLSLattice;

typedef struct NLSLayout {
    int channels;
    const char *name;
    uint32_t tag;
    const uint32_t *labels;
    int nlabels;
} NLSLayout;

/* 0 on success, -1 when the count is outside 1..8. */
int nls_pack_header(int channels, uint8_t out[NLS_HEADER_SIZE]);

/* Version 2 header. sample_rate is the floating rate for every class.
   lossless uses width 1..4. lossy uses quantum, or 256 when quantum is 0. */
int nls_header_span(int version);
int nls_parse_bit_ok(unsigned parse_bit);

/* 0 on success for dimensions 1..11. Dimension 6 is the tesseract. */
int nls_lattice(int dimension, NLSLattice *out);

/* The blockcode pattern on the origin of every lattice. */
const char *nls_lattice_origin_pattern(void);

/* 1-based channel. 1..2048 are hypercube vertices. 2049..2084 are the
   ::nls transport, grouped as 6 axes of 6 bytes. */
int nls_parse_bit_place(unsigned parse_bit, int *is_transport,
                        int *axis, int *byte_in_axis);

/* Flip one axis. The origin pattern is AB.2:4.P&B.F1. The first edge,
   [0,0,0,0,0,0] to [1,0,0,0,0,0], is AABB.2:4.P&B.F1. */
int nls_tesseract_step(const uint8_t from[NLS_TESSERACT_DIM], int axis,
                       uint8_t to[NLS_TESSERACT_DIM], const char **pattern);

/* Push stores one ±1 gradient. Pop returns the newest one first and
   steps the vertex back by that same gradient. */
void nls_parser_init(NLSParser *parser);
int nls_parser_push(NLSParser *parser, int axis, int gradient);
int nls_parser_pop(NLSParser *parser, int *axis, int *gradient);
int nls_pack_header_v2(const NLSHeader *header, uint8_t *out);

/* 0 on success, -1 when the bytes are not a v1 or v2 header.
   Version 1 is nonloss at 48000. */
int nls_parse_header(const uint8_t *data, size_t size, NLSHeader *out);

int nls_frame_bytes(int channels);
int nls_payload_frame_bytes(const NLSHeader *header);
const char *nls_class_name(int class_id);

int nls_coder_init(NLSCoder *coder, const NLSHeader *header);
void nls_coder_reset(NLSCoder *coder);
int nls_coder_encode_frame(NLSCoder *coder, const int32_t *s32, uint8_t *dst);
int nls_coder_decode_frame(NLSCoder *coder, const uint8_t *src, int32_t *s32);

/* Whole-file encoder and decoder. s32 samples are high-24.
   The result is one catalog file. Channel-split WAVs are not written.
   *out is malloc'd. */
int nls_file_encode(int class_id, int channels, float sample_rate, float quantum,
                    unsigned parse_bit, const int32_t *s32, size_t frames,
                    uint8_t **out, size_t *out_size);
int nls_file_decode(const uint8_t *data, size_t size, NLSHeader *header,
                    int32_t **s32, size_t *frames);

/* The chain's four catalog numbers for an audio-only file.
   duration/600, size_MB/500, Mbit/s/10, picture aspect 1.
   Each value is rounded to four decimals and capped at 2. */
int nls_catalog_vector(uint64_t file_bytes, uint64_t frames, float sample_rate,
                       double out[4]);

/* NULL when channels is outside the profile. */
const NLSLayout *nls_layout_for_channels(int channels);

/* The six stock tags. Quad and 6.1 are absent; their tag is descriptions. */
int nls_stock_tags(const uint32_t **tags, int *count);

/* High 24 bits of each S32 sample, written as little-endian 24-bit. */
void nls_s32_to_s24le(const int32_t *src, uint8_t *dst, size_t count);
void nls_s24le_to_s32(const uint8_t *src, int32_t *dst, size_t count);

/* Rounded, clipped 24-bit store. NaN becomes silence. */
void nls_f32_to_s24le(const float *src, uint8_t *dst, size_t count);
void nls_s24le_to_f32(const uint8_t *src, float *dst, size_t count);

void nls_f32_planar_to_s24le(const float *const *planes, int channels,
                             size_t frames, uint8_t *dst);
void nls_s24le_to_f32_planar(const uint8_t *src, float *const *planes,
                             int channels, size_t frames);

#endif /* NLS_BYTES_H */
