/* Identity packet queue for the NLS Codec payload.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT
*/

#include "nls_stream.h"

#include "nls_bytes.h"

#include <stdlib.h>
#include <string.h>

int nls_stream_init(NLSStream *stream, int channels)
{
    if (!stream || nls_frame_bytes(channels) == 0)
        return -1;
    memset(stream, 0, sizeof *stream);
    stream->channels = channels;
    stream->frame_bytes = nls_frame_bytes(channels);
    return 0;
}

int nls_stream_init_frame(NLSStream *stream, int frame_bytes)
{
    if (!stream || frame_bytes < 1)
        return -1;
    memset(stream, 0, sizeof *stream);
    stream->frame_bytes = frame_bytes;
    return 0;
}

void nls_stream_reset(NLSStream *stream)
{
    if (!stream)
        return;
    stream->size = 0;
    stream->eof = 0;
}

void nls_stream_free(NLSStream *stream)
{
    if (!stream)
        return;
    free(stream->data);
    stream->data = NULL;
    stream->size = 0;
    stream->capacity = 0;
    stream->eof = 0;
}

static int nls_stream_grow(NLSStream *stream, size_t need)
{
    size_t capacity;
    uint8_t *data;

    if (need <= stream->capacity)
        return 0;
    capacity = stream->capacity ? stream->capacity : 4096;
    while (capacity < need) {
        if (capacity > SIZE_MAX / 2) {
            capacity = need;
            break;
        }
        capacity *= 2;
    }
    data = realloc(stream->data, capacity);
    if (!data)
        return -1;
    stream->data = data;
    stream->capacity = capacity;
    return 0;
}

int nls_stream_append(NLSStream *stream, const void *data, size_t *io_bytes,
                      size_t *io_packets)
{
    size_t frame, bytes, packets, take;
    const uint8_t *src;

    if (!stream || !io_bytes || stream->frame_bytes < 1)
        return -1;
    frame = (size_t)stream->frame_bytes;
    bytes = *io_bytes;
    if (bytes == 0) {
        stream->eof = 1;
        if (io_packets)
            *io_packets = 0;
        return 0;
    }
    if (!data || frame == 0)
        return -1;

    if (io_packets) {
        packets = *io_packets;
        if (packets > SIZE_MAX / frame)
            return -1;
        if (bytes < packets * frame) {
            *io_bytes = 0;
            *io_packets = 0;
            return -1;
        }
        take = packets * frame;
    } else {
        if (bytes % frame) {
            *io_bytes = 0;
            return -1;
        }
        take = bytes;
        packets = take / frame;
    }

    if (stream->size > SIZE_MAX - take)
        return -2;
    if (nls_stream_grow(stream, stream->size + take) != 0)
        return -2;
    src = data;
    memcpy(stream->data + stream->size, src, take);
    stream->size += take;
    *io_bytes = take;
    if (io_packets)
        *io_packets = packets;
    return 0;
}

int nls_stream_produce(NLSStream *stream, void *out, size_t *io_bytes,
                       size_t *io_packets, int *status)
{
    size_t frame, have, want, fit, count, bytes;

    if (!stream || !io_bytes || !io_packets || !status)
        return -1;
    frame = (size_t)stream->frame_bytes;
    if (frame == 0)
        return -1;

    have = stream->size / frame;
    want = *io_packets;
    fit = *io_bytes / frame;
    if (want == 0) {
        *io_bytes = 0;
        *io_packets = 0;
        if (have > 0)
            *status = NLS_PRODUCE_HAS_MORE;
        else if (stream->eof)
            *status = NLS_PRODUCE_EOF;
        else
            *status = NLS_PRODUCE_SUCCESS;
        return 0;
    }
    if (have > 0 && fit == 0) {
        *io_bytes = 0;
        *io_packets = 0;
        *status = NLS_PRODUCE_FAILURE;
        return -1;
    }

    count = have;
    if (count > want)
        count = want;
    if (count > fit)
        count = fit;
    bytes = count * frame;
    if (bytes > 0) {
        if (!out) {
            *status = NLS_PRODUCE_FAILURE;
            return -1;
        }
        memcpy(out, stream->data, bytes);
        if (stream->size > bytes)
            memmove(stream->data, stream->data + bytes, stream->size - bytes);
        stream->size -= bytes;
    }
    *io_bytes = bytes;
    *io_packets = count;

    if (count == 0 && stream->eof)
        *status = NLS_PRODUCE_EOF;
    else if (count == 0)
        *status = NLS_PRODUCE_NEEDS_MORE;
    else if (stream->size > 0)
        *status = NLS_PRODUCE_HAS_MORE;
    else
        *status = NLS_PRODUCE_SUCCESS;
    return 0;
}
