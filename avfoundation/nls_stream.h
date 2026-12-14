/* Identity packet queue for the NLS Codec payload.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT

   One packet is one frame of interleaved little-endian 24-bit samples.
   Produce status values match AudioCodecProduceOutputPacket*.
*/

#ifndef NLS_STREAM_H
#define NLS_STREAM_H

#include <stddef.h>
#include <stdint.h>

#define NLS_PRODUCE_FAILURE    1
#define NLS_PRODUCE_SUCCESS    2
#define NLS_PRODUCE_HAS_MORE   3
#define NLS_PRODUCE_NEEDS_MORE 4
#define NLS_PRODUCE_EOF        5

typedef struct NLSStream {
    uint8_t *data;
    size_t size;
    size_t capacity;
    int channels;
    int frame_bytes;
    int eof;
} NLSStream;

/* 0 on success, -1 when channels is outside the profile. */
int nls_stream_init(NLSStream *stream, int channels);

/* One packet is frame_bytes long. Used when the class is not nonloss. */
int nls_stream_init_frame(NLSStream *stream, int frame_bytes);
void nls_stream_reset(NLSStream *stream);
void nls_stream_free(NLSStream *stream);

/* *io_bytes is the input length and becomes the number of bytes consumed.
   io_packets may be NULL. When it is set, *io_packets limits the consume
   and becomes the number of packets consumed.
   A zero length marks end of input. A partial packet is rejected and
   nothing is consumed.
   Returns 0, -1 on a short packet, -2 when the queue cannot grow. */
int nls_stream_append(NLSStream *stream, const void *data, size_t *io_bytes,
                      size_t *io_packets);

/* *io_bytes is the output capacity and becomes the bytes written.
   *io_packets is the request and becomes the packets written.
   *status is an NLS_PRODUCE_* value.
   Returns 0, or -1 when a packet was requested and the output hold
   is smaller than one frame. */
int nls_stream_produce(NLSStream *stream, void *out, size_t *io_bytes,
                       size_t *io_packets, int *status);

#endif /* NLS_STREAM_H */
