/* Linux-side check of the NLS Codec profile the Mac build uses.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT
*/

#include "nls_bytes.h"
#include "nls_stream.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void expect(int condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "fail: %s\n", message);
        failures++;
    }
}

static void expect_bytes(const uint8_t *got, const uint8_t *want, size_t size,
                         const char *message)
{
    if (memcmp(got, want, size) != 0) {
        fprintf(stderr, "fail: %s\n", message);
        failures++;
    }
}

static void check_header(void)
{
    static const uint8_t stereo[16] = {
        0x4e, 0x4c, 0x53, 0x43, 0x01, 0x02, 0x00, 0x00,
        0x80, 0xbb, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    uint8_t header[16];
    NLSHeader parsed;
    int channels;
    const char *names[] = {
        "mono", "stereo", "3.0", "quad", "5.0", "5.1", "6.1", "7.1"
    };

    expect(nls_pack_header(2, header) == 0, "pack stereo header");
    expect_bytes(header, stereo, 16, "stereo header bytes");
    expect(nls_parse_header(header, 16, &parsed) == 0, "parse stereo header");
    expect(parsed.channels == 2, "stereo channel count");

    for (channels = 1; channels <= 8; channels++) {
        const NLSLayout *layout;
        expect(nls_pack_header(channels, header) == 0, "pack header");
        expect(nls_parse_header(header, 16, &parsed) == 0, "parse header");
        expect(parsed.channels == channels, "channel count roundtrip");
        layout = nls_layout_for_channels(channels);
        expect(layout != NULL, "layout exists");
        expect(layout && strcmp(layout->name, names[channels - 1]) == 0, "layout name");
        expect(layout && layout->nlabels == channels, "label count");
    }

    header[4] = 9;
    expect(nls_parse_header(header, 16, &parsed) != 0, "reject version 9");
    expect(parsed.version == NLS_VERSION || nls_parse_header(stereo, 16, &parsed) == 0,
           "v1 still parses");
    expect(parsed.class_id == NLS_CLASS_NONLOSS, "v1 is nonloss");
    expect(parsed.sample_rate == 48000.0f, "v1 rate");
    expect(nls_parse_header(stereo, 15, &parsed) != 0, "reject short header");
    expect(nls_parse_header((const uint8_t *)"WAVErestofheader!!", 16, &parsed) != 0,
           "reject WAVE");
    expect(nls_pack_header(0, header) != 0, "reject 0 channels");
    expect(nls_pack_header(9, header) != 0, "reject 9 channels");

    expect(nls_pack_header(2, header) == 0, "repack stereo");
    header[6] = 1;
    expect(nls_parse_header(header, 16, &parsed) != 0, "reject reserved");
    header[6] = 0;
    header[8] = 0;
    expect(nls_parse_header(header, 16, &parsed) != 0, "reject sample rate");
}

static void check_samples(void)
{
    static const int32_t endpoints[] = {
        0, 256, -256, (int32_t)0x7FFFFF00u, (int32_t)0x80000000u
    };
    static const int32_t stereo_s32[] = { 256, -256, 512, -512 };
    static const uint8_t stereo_le[] = {
        0x01, 0x00, 0x00, 0xff, 0xff, 0xff,
        0x02, 0x00, 0x00, 0xfe, 0xff, 0xff
    };
    int32_t decoded[5];
    uint8_t encoded[12];
    float unit = (float)(1.0 / 8388608.0);
    float neg_unit = -unit;
    float one = 1.0f;
    float neg_one = -1.0f;
    float planes_l[2];
    float planes_r[2];
    float *planes[2];
    uint8_t planar[12];
    uint8_t from_float[3];

    nls_s32_to_s24le(endpoints, encoded, 5);
    nls_s24le_to_s32(encoded, decoded, 5);
    expect(memcmp(decoded, endpoints, sizeof endpoints) == 0, "s32 endpoints");

    nls_s32_to_s24le(stereo_s32, encoded, 4);
    expect_bytes(encoded, stereo_le, 12, "stereo interleave");

    nls_f32_to_s24le(&unit, from_float, 1);
    expect(from_float[0] == 0x01 && from_float[1] == 0x00 && from_float[2] == 0x00,
           "float one lsb");
    nls_f32_to_s24le(&neg_unit, from_float, 1);
    expect(from_float[0] == 0xff && from_float[1] == 0xff && from_float[2] == 0xff,
           "float minus one lsb");
    nls_f32_to_s24le(&one, from_float, 1);
    expect(from_float[0] == 0xff && from_float[1] == 0xff && from_float[2] == 0x7f,
           "float +1 clips");
    nls_f32_to_s24le(&neg_one, from_float, 1);
    expect(from_float[0] == 0x00 && from_float[1] == 0x00 && from_float[2] == 0x80,
           "float -1");

    planes_l[0] = unit;
    planes_l[1] = one;
    planes_r[0] = neg_unit;
    planes_r[1] = neg_one;
    planes[0] = planes_l;
    planes[1] = planes_r;
    nls_f32_planar_to_s24le((const float *const *)planes, 2, 2, planar);
    expect(planar[0] == 0x01 && planar[3] == 0xff && planar[6] == 0xff && planar[9] == 0x00,
           "planar interleave");
}

static void check_layouts(void)
{
    static const uint32_t quad[] = {
        NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_REAR_LEFT, NLS_LABEL_REAR_RIGHT
    };
    static const uint32_t six_one[] = {
        NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_CENTER, NLS_LABEL_LFE,
        NLS_LABEL_CENTER_SURROUND, NLS_LABEL_LEFT_SURROUND, NLS_LABEL_RIGHT_SURROUND
    };
    static const uint32_t seven_one[] = {
        NLS_LABEL_LEFT, NLS_LABEL_RIGHT, NLS_LABEL_CENTER, NLS_LABEL_LFE,
        NLS_LABEL_REAR_LEFT, NLS_LABEL_REAR_RIGHT,
        NLS_LABEL_LEFT_SURROUND, NLS_LABEL_RIGHT_SURROUND
    };
    const uint32_t *tags = NULL;
    int count = 0;
    int i;
    const NLSLayout *layout;

    layout = nls_layout_for_channels(1);
    expect(layout && layout->tag == NLS_TAG_MONO, "mono tag");
    expect(layout && layout->labels[0] == NLS_LABEL_CENTER, "mono is center");

    layout = nls_layout_for_channels(4);
    expect(layout && layout->tag == NLS_TAG_USE_DESCRIPTIONS, "quad uses descriptions");
    expect(layout && memcmp(layout->labels, quad, sizeof quad) == 0, "quad order");

    layout = nls_layout_for_channels(5);
    expect(layout && layout->tag == NLS_TAG_WAVE_5_0_B, "5.0 rear tag");
    layout = nls_layout_for_channels(6);
    expect(layout && layout->tag == NLS_TAG_WAVE_5_1_B, "5.1 rear tag");

    layout = nls_layout_for_channels(7);
    expect(layout && layout->tag == NLS_TAG_USE_DESCRIPTIONS, "6.1 uses descriptions");
    expect(layout && memcmp(layout->labels, six_one, sizeof six_one) == 0, "6.1 order");

    layout = nls_layout_for_channels(8);
    expect(layout && layout->tag == NLS_TAG_WAVE_7_1, "7.1 tag");
    expect(layout && memcmp(layout->labels, seven_one, sizeof seven_one) == 0, "7.1 order");

    expect(nls_stock_tags(&tags, &count) == 0, "stock tags");
    expect(count == 6, "six stock tags");
    for (i = 0; i < count; i++)
        expect(tags[i] != NLS_TAG_USE_DESCRIPTIONS, "stock tag is a real tag");
    expect(nls_layout_for_channels(0) == NULL, "no zero layout");
    expect(nls_layout_for_channels(9) == NULL, "no nine layout");
}

static void check_stream(void)
{
    static const uint8_t stereo_le[] = {
        0x01, 0x00, 0x00, 0xff, 0xff, 0xff,
        0x02, 0x00, 0x00, 0xfe, 0xff, 0xff
    };
    NLSStream stream;
    uint8_t out[12];
    size_t bytes, packets;
    int status;
    uint8_t partial[7];

    expect(nls_stream_init(&stream, 2) == 0, "stream init");
    memset(partial, 0, sizeof partial);
    bytes = 7;
    expect(nls_stream_append(&stream, partial, &bytes, NULL) == -1, "reject partial");
    expect(stream.size == 0, "partial consumed nothing");

    bytes = 12;
    packets = 1;
    expect(nls_stream_append(&stream, stereo_le, &bytes, &packets) == 0, "append one");
    expect(bytes == 6 && packets == 1, "one packet consumed");

    bytes = sizeof out;
    packets = 1;
    expect(nls_stream_produce(&stream, out, &bytes, &packets, &status) == 0, "produce one");
    expect(bytes == 6 && packets == 1 && status == NLS_PRODUCE_SUCCESS, "one packet out");
    expect_bytes(out, stereo_le, 6, "first frame");

    bytes = 12;
    expect(nls_stream_append(&stream, stereo_le, &bytes, NULL) == 0, "append both");
    bytes = 6;
    packets = 2;
    expect(nls_stream_produce(&stream, out, &bytes, &packets, &status) == 0, "produce limited");
    expect(packets == 1 && status == NLS_PRODUCE_HAS_MORE, "more remains");
    bytes = 1;
    packets = 1;
    expect(nls_stream_produce(&stream, out, &bytes, &packets, &status) == -1, "short output");
    expect(status == NLS_PRODUCE_FAILURE, "failure status");
    bytes = sizeof out;
    packets = 1;
    expect(nls_stream_produce(&stream, out, &bytes, &packets, &status) == 0, "produce rest");
    expect(status == NLS_PRODUCE_SUCCESS, "queue empty");

    bytes = 0;
    expect(nls_stream_append(&stream, NULL, &bytes, NULL) == 0, "eof");
    bytes = sizeof out;
    packets = 1;
    expect(nls_stream_produce(&stream, out, &bytes, &packets, &status) == 0, "produce eof");
    expect(packets == 0 && status == NLS_PRODUCE_EOF, "at eof");

    nls_stream_free(&stream);
}

static void check_classes(void)
{
    static const float rates[] = { 44100.0f, 48000.0f, 96000.0f };
    int32_t quiet[8] = { 0, 256, 0, -256, 512, -512, 256, 0 };
    int32_t jump[2];
    int32_t held[4];
    int32_t *decoded = NULL;
    uint8_t *file = NULL;
    size_t bytes = 0, frames = 0;
    NLSHeader header;
    double vector[4];
    int rate_i, i;
    const char *names[] = { "lossy", "lossless", "nonloss" };

    jump[0] = 0;
    jump[1] = (int32_t)0x7FFFFF00u;
    held[0] = held[1] = held[2] = held[3] = 10000 << 8;

    for (i = 0; i < NLS_CLASS_COUNT; i++)
        expect(strcmp(nls_class_name(i), names[i]) == 0, "class name");

    for (rate_i = 0; rate_i < 3; rate_i++) {
        expect(nls_file_encode(NLS_CLASS_NONLOSS, 2, rates[rate_i], 0, 0,
                               quiet, 4, &file, &bytes) == 0, "encode nonloss");
        expect(nls_file_decode(file, bytes, &header, &decoded, &frames) == 0, "decode nonloss");
        expect(header.class_id == NLS_CLASS_NONLOSS, "nonloss class");
        expect(header.sample_rate == rates[rate_i], "floating rate");
        expect(frames == 4 && memcmp(decoded, quiet, sizeof quiet) == 0, "nonloss exact");
        free(decoded);
        free(file);
        decoded = NULL;
        file = NULL;
    }

    expect(nls_file_encode(NLS_CLASS_LOSSLESS, 2, 44100.0f, 0, 0, quiet, 4, &file, &bytes) == 0,
           "encode lossless quiet");
    expect(nls_file_decode(file, bytes, &header, &decoded, &frames) == 0, "decode lossless");
    expect(header.class_id == NLS_CLASS_LOSSLESS && header.width == 1, "quiet width 1");
    expect(memcmp(decoded, quiet, sizeof quiet) == 0, "lossless exact");
    free(decoded);
    free(file);

    expect(nls_file_encode(NLS_CLASS_LOSSLESS, 1, 96000.0f, 0, 0, jump, 2, &file, &bytes) == 0,
           "encode lossless jump");
    expect(nls_file_decode(file, bytes, &header, &decoded, &frames) == 0, "decode jump");
    expect(header.width == 3, "jump fits in 3 bytes");
    expect(decoded[0] == jump[0] && decoded[1] == jump[1], "jump exact");
    free(decoded);
    free(file);

    expect(nls_file_encode(NLS_CLASS_LOSSY, 1, 22050.0f, 256.0f, 0, held, 4, &file, &bytes) == 0,
           "encode lossy");
    expect(nls_file_decode(file, bytes, &header, &decoded, &frames) == 0, "decode lossy");
    expect(header.class_id == NLS_CLASS_LOSSY, "lossy class");
    expect(header.sample_rate == 22050.0f, "lossy floating rate");
    expect(header.quantum == 256.0f, "quantum");
    expect(frames == 4, "lossy frames");
    for (i = 0; i < 4; i++) {
        int32_t err = (decoded[i] >> 8) - 10000;
        if (err < 0)
            err = -err;
        expect(err <= 128, "lossy error within quantum");
    }
    free(decoded);
    {
        int32_t *again = NULL;
        uint8_t *second = NULL;
        size_t second_bytes = 0, again_frames = 0;
        NLSHeader again_header;
        expect(nls_file_decode(file, bytes, &again_header, &again, &again_frames) == 0,
               "lossy stable decode");
        expect(nls_file_encode(NLS_CLASS_LOSSY, 1, 22050.0f, 256.0f, 0, again, again_frames,
                               &second, &second_bytes) == 0, "reencode lossy");
        expect(second_bytes == bytes && memcmp(second, file, bytes) == 0, "lossy idempotent");
        free(again);
        free(second);
    }
    free(file);

    expect(nls_catalog_vector(288016, 48000, 48000.0f, vector) == 0, "catalog vector");
    expect(vector[0] == 17.0 / 10000.0, "catalog duration");
    expect(vector[3] == 1.0, "catalog aspect is audio-only");
    expect(vector[0] <= 2.0 && vector[1] <= 2.0 && vector[2] <= 2.0, "catalog cap");

    expect(NLS_PARSE_BITS == 2084, "parse-bit capacity");
    expect(nls_parse_bit_ok(0) && nls_parse_bit_ok(1) && nls_parse_bit_ok(2084),
           "parse-bit channels");
    expect(!nls_parse_bit_ok(2085), "parse-bit 2085 is past the end");
    expect(nls_file_encode(NLS_CLASS_NONLOSS, 2, 48000.0f, 0, 2084, quiet, 4, &file, &bytes) == 0,
           "encode parse-bit 2084");
    expect(nls_file_decode(file, bytes, &header, &decoded, &frames) == 0, "decode parse-bit");
    expect(header.parse_bit == 2084, "parse-bit roundtrip");
    expect(header.channels == 2, "speakers stay stereo");
    free(decoded);
    free(file);
    expect(nls_file_encode(NLS_CLASS_LOSSY, 1, 48000.0f, 256.0f, 2084, held, 4, &file, &bytes) == 0,
           "lossy keeps a parse-bit channel");
    expect(nls_file_decode(file, bytes, &header, &decoded, &frames) == 0, "decode lossy parse-bit");
    expect(header.parse_bit == 2084 && header.channels == 1, "lossy parse-bit is not a speaker");
    free(decoded);
    free(file);
    expect(nls_file_encode(NLS_CLASS_LOSSLESS, 1, 48000.0f, 0, 2085, jump, 2, &file, &bytes) != 0,
           "reject parse-bit 2085");
    expect(nls_pack_header(9, (uint8_t[16]){0}) != 0, "speakers stay within 8");
}

static void check_lattice(void)
{
    static const unsigned vertices[] = {
        2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048
    };
    static const unsigned edges[] = {
        1, 4, 12, 32, 80, 192, 448, 1024, 2304, 5120, 11264
    };
    static const char *names[] = {
        "line", "square", "hypercube", "hypercube", "hypercube",
        "tesseract", "hypercube", "hypercube", "hypercube",
        "hypercube", "hypercube"
    };
    uint8_t origin[NLS_TESSERACT_DIM] = { 0, 0, 0, 0, 0, 0 };
    uint8_t next[NLS_TESSERACT_DIM];
    const char *pattern = NULL;
    NLSLattice lattice;
    int dimension;
    int transport = 0;
    int axis = -1;
    int byte_in_axis = -1;

    expect(NLS_HYPERCUBE_VERTICES + NLS_TRANSPORT_BYTES == 2084, "2048 plus 36");
    expect(NLS_TRANSPORT_BYTES / NLS_TESSERACT_DIM == 6, "36/6");
    expect(NLS_AXIS_BYTES == 6, "six bytes on an axis");

    for (dimension = 1; dimension <= 11; dimension++) {
        expect(nls_lattice(dimension, &lattice) == 0, "lattice");
        expect(lattice.vertices == vertices[dimension - 1], "vertices");
        expect(lattice.edges == edges[dimension - 1], "edges");
        expect(strcmp(lattice.name, names[dimension - 1]) == 0, "lattice name");
        expect(strcmp(nls_lattice_origin_pattern(), "AB.2:4.P&B.F1") == 0,
               "origin pattern");
    }
    expect(nls_lattice(1, &lattice) == 0 && lattice.edges == 1, "line has one degree of freedom");
    expect(nls_lattice(6, &lattice) == 0 && lattice.vertices == 64 && lattice.edges == 192,
           "tesseract is the six-dimensional square");

    expect(nls_tesseract_step(origin, 0, next, &pattern) == 0, "first edge");
    expect(next[0] == 1 && next[1] == 0 && next[5] == 0, "flip the first axis");
    expect(pattern && strcmp(pattern, "AABB.2:4.P&B.F1") == 0, "first edge pattern");
    expect(nls_tesseract_step(next, 0, origin, &pattern) == 0, "step back");
    expect(pattern && strcmp(pattern, "AB.2:4.P&B.F1") == 0, "back at the origin");

    expect(nls_parse_bit_place(1, &transport, &axis, &byte_in_axis) == 0 && transport == 0,
           "first vertex is not transport");
    expect(nls_parse_bit_place(2048, &transport, NULL, NULL) == 0 && transport == 0,
           "last vertex");
    expect(nls_parse_bit_place(2049, &transport, &axis, &byte_in_axis) == 0, "transport starts");
    expect(transport == 1 && axis == 0 && byte_in_axis == 0, "first transport byte");
    expect(nls_parse_bit_place(2084, &transport, &axis, &byte_in_axis) == 0, "last transport byte");
    expect(transport == 1 && axis == 5 && byte_in_axis == 5, "sixth byte of the sixth axis");
}

static void check_parser(void)
{
    NLSParser parser;
    int axis = -1;
    int gradient = 0;
    const char *pattern = NULL;
    uint8_t stepped[NLS_TESSERACT_DIM];

    nls_parser_init(&parser);
    expect(parser.depth == 0, "parser starts empty");
    expect(nls_parser_pop(&parser, &axis, &gradient) != 0, "empty pop");
    expect(nls_parser_push(&parser, 0, 2) != 0, "reject a gradient other than plus or minus 1");
    expect(nls_parser_push(&parser, 0, NLS_GRADIENT_PLUS) == 0, "push plus on axis 0");
    expect(parser.vertex[0] == 1 && parser.depth == 1, "first edge");
    expect(nls_tesseract_step((uint8_t[NLS_TESSERACT_DIM]){0}, 0, stepped, &pattern) == 0,
           "named first edge");
    expect(memcmp(parser.vertex, stepped, sizeof stepped) == 0, "parser vertex matches the edge");
    expect(pattern && strcmp(pattern, NLS_PATTERN_EDGE0) == 0, "plus one reaches AABB");

    expect(nls_parser_push(&parser, 1, NLS_GRADIENT_MINUS) != 0, "minus needs a 1");
    expect(nls_parser_push(&parser, 1, NLS_GRADIENT_PLUS) == 0, "push plus on axis 1");
    expect(nls_parser_push(&parser, 0, NLS_GRADIENT_MINUS) == 0, "push minus on axis 0");
    expect(parser.vertex[0] == 0 && parser.vertex[1] == 1, "vertex after three pushes");

    expect(nls_parser_pop(&parser, &axis, &gradient) == 0, "pop last");
    expect(axis == 0 && gradient == NLS_GRADIENT_MINUS, "last in is first out");
    expect(parser.vertex[0] == 1 && parser.vertex[1] == 1, "undo the minus");
    expect(nls_parser_pop(&parser, &axis, &gradient) == 0, "pop middle");
    expect(axis == 1 && gradient == NLS_GRADIENT_PLUS, "middle gradient");
    expect(nls_parser_pop(&parser, &axis, &gradient) == 0, "pop first");
    expect(axis == 0 && gradient == NLS_GRADIENT_PLUS, "first gradient last");
    expect(parser.depth == 0 && parser.vertex[0] == 0 && parser.vertex[1] == 0,
           "parser back at the origin");
}

int main(void)
{
    check_header();
    check_samples();
    check_layouts();
    check_stream();
    check_classes();
    check_lattice();
    check_parser();
    if (failures) {
        fprintf(stderr, "nls avfoundation profile check failed: %d\n", failures);
        return 1;
    }
    printf("nls avfoundation profile checks passed\n");
    return 0;
}
