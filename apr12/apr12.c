/* APR12 player. The picture clock is borrowed from the 48 kHz file.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT
*/

#include "apr12.h"
#include "nls_bytes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char *apr12_codename(void)
{
    return APR12_CODENAME;
}

uint32_t apr12_hold_samples(uint16_t delay_cs)
{
    return (uint32_t)delay_cs * (uint32_t)(NLS_SAMPLE_RATE / 100);
}

void apr12_close(APR12Player *player)
{
    if (!player)
        return;
    free(player->delay_cs);
    player->delay_cs = NULL;
}

static void apr12_fail(APR12Player *player)
{
    apr12_close(player);
    if (player)
        memset(player, 0, sizeof *player);
}

static int apr12_sub(const uint8_t **pp, const uint8_t *end,
                     const uint8_t **data, size_t *len)
{
    const uint8_t *p = *pp;
    size_t n;

    if (p >= end)
        return -1;
    n = *p++;
    if (n == 0) {
        *pp = p;
        *len = 0;
        return 0;
    }
    if (n > APR12_SUBBLOCK_MAX || p + n > end)
        return -1;
    *data = p;
    *len = n;
    *pp = p + n;
    return 1;
}

static void apr12_scan(const uint8_t *data, size_t len, uint32_t *shift,
                       int *filled, int *found)
{
    size_t i;

    for (i = 0; i < len; i++) {
        *shift = (*shift << 8) | data[i];
        if (*filled < 4)
            (*filled)++;
        if (*filled == 4 && *shift == 0x4E4C5343u)
            *found = 1;
    }
}

static int apr12_add_frame(APR12Player *player, int delay_cs)
{
    uint16_t *next;

    if (delay_cs < 0 || delay_cs > 65535)
        return -1;
    if (player->frames >= APR12_MAX_FRAMES)
        return -1;
    next = realloc(player->delay_cs,
                   (size_t)(player->frames + 1) * sizeof *next);
    if (!next)
        return -1;
    player->delay_cs = next;
    player->delay_cs[player->frames++] = (uint16_t)delay_cs;
    return 0;
}

static int apr12_extension(APR12Player *player, const uint8_t **pp,
                           const uint8_t *end, int *pending, int *have_delay)
{
    const uint8_t *p = *pp;
    uint8_t label;
    int index = 0;
    int netscape = 0;
    int stash = 0;
    uint32_t shift = 0;
    int filled = 0;

    if (p >= end)
        return -1;
    label = *p++;
    for (;;) {
        const uint8_t *data;
        size_t len;
        int rc = apr12_sub(&p, end, &data, &len);

        if (rc < 0)
            return -1;
        if (rc == 0)
            break;
        if (index == 0 && label == 0xF9) {
            if (len < 4)
                return -1;
            *pending = (int)data[1] | ((int)data[2] << 8);
            *have_delay = 1;
        }
        if (index == 0 && label == 0xFF && len == 11 &&
            memcmp(data, "NETSCAPE2.0", 11) == 0)
            netscape = 1;
        else if (netscape && len >= 3 && data[0] == 0x01)
            player->repeat = (int)data[1] | ((int)data[2] << 8);
        if (label == 0xFE || label == 0xFF)
            apr12_scan(data, len, &shift, &filled, &stash);
        index++;
    }
    if (label == 0xFE)
        player->foreign_comments++;
    if (label == 0xFF && !netscape)
        player->foreign_applications++;
    if (stash)
        player->private_stashes++;
    if (label == 0x01)
        *have_delay = 0;
    *pp = p;
    return 0;
}

static int apr12_image(APR12Player *player, const uint8_t **pp,
                       const uint8_t *end, int *pending, int *have_delay)
{
    const uint8_t *p = *pp;
    const uint8_t *data;
    size_t len;
    unsigned packed;
    size_t colors;
    int delay;
    int rc;

    if ((size_t)(end - p) < 9)
        return -1;
    p += 8;
    packed = *p++;
    if (packed & 0x80u) {
        colors = (size_t)3 << ((packed & 7u) + 1);
        if ((size_t)(end - p) < colors)
            return -1;
        p += colors;
    }
    if (p >= end)
        return -1;
    p++;
    for (;;) {
        rc = apr12_sub(&p, end, &data, &len);
        if (rc < 0)
            return -1;
        if (rc == 0)
            break;
        (void)data;
    }
    delay = *have_delay ? *pending : 0;
    *have_delay = 0;
    if (apr12_add_frame(player, delay) != 0)
        return -1;
    *pp = p;
    return 0;
}

static int apr12_parse_gif(APR12Player *player, const uint8_t *gif, size_t len)
{
    const uint8_t *p = gif;
    const uint8_t *end = gif + len;
    unsigned packed;
    size_t colors;
    int pending = 0;
    int have_delay = 0;
    int trailer = 0;

    if (!gif || len < 13)
        return -1;
    if (memcmp(gif, "GIF89a", 6) == 0)
        player->version = 89;
    else if (memcmp(gif, "GIF87a", 6) == 0)
        player->version = 87;
    else
        return -1;
    player->width = (int)gif[6] | ((int)gif[7] << 8);
    player->height = (int)gif[8] | ((int)gif[9] << 8);
    packed = gif[10];
    p = gif + 13;
    if (packed & 0x80u) {
        colors = (size_t)3 << ((packed & 7u) + 1);
        if ((size_t)(end - p) < colors)
            return -1;
        p += colors;
    }
    while (p < end) {
        uint8_t tag = *p++;

        if (tag == 0x3B) {
            if (p != end)
                return -1;
            trailer = 1;
            break;
        }
        if (tag == 0x21) {
            if (apr12_extension(player, &p, end, &pending, &have_delay) != 0)
                return -1;
            continue;
        }
        if (tag == 0x2C) {
            if (apr12_image(player, &p, end, &pending, &have_delay) != 0)
                return -1;
            continue;
        }
        return -1;
    }
    if (!trailer || player->frames < 1)
        return -1;
    return 0;
}

static int apr12_bind_sound(APR12Player *player, const uint8_t *nls, size_t len)
{
    NLSHeader header;
    int span;
    size_t payload;
    size_t frame_bytes;

    if (!nls || nls_parse_header(nls, len, &header) != 0)
        return -1;
    if (header.version != NLS_VERSION || header.sample_rate != (float)NLS_SAMPLE_RATE)
        return -1;
    span = nls_header_span(header.version);
    if (span != NLS_HEADER_SIZE || len < (size_t)span)
        return -1;
    frame_bytes = (size_t)nls_frame_bytes(header.channels);
    payload = len - (size_t)span;
    if (frame_bytes == 0 || payload % frame_bytes)
        return -1;
    player->channels = header.channels;
    player->sample_rate = NLS_SAMPLE_RATE;
    player->sound_frames = payload / frame_bytes;
    player->pcm = nls + span;
    return 0;
}

int apr12_open(APR12Player *player, const uint8_t *gif, size_t gif_len,
               const uint8_t *nls, size_t nls_len)
{
    if (!player)
        return APR12_ERR;
    free(player->delay_cs);
    memset(player, 0, sizeof *player);
    player->repeat = -1;
    if (apr12_parse_gif(player, gif, gif_len) != 0) {
        apr12_fail(player);
        return APR12_ERR_PICTURE;
    }
    if (apr12_bind_sound(player, nls, nls_len) != 0) {
        apr12_fail(player);
        return APR12_ERR_SOUND;
    }
    return APR12_OK;
}

void apr12_start(APR12Player *player)
{
    if (!player)
        return;
    player->sample = 0;
    player->started = 1;
}

int apr12_seek(APR12Player *player, uint64_t sample)
{
    if (!player || !player->started)
        return APR12_ERR;
    player->sample = sample;
    return APR12_OK;
}

int apr12_pull(APR12Player *player, uint8_t *dst, size_t frames, size_t *got)
{
    size_t frame_bytes;
    size_t avail;
    size_t bytes;

    if (!player || !player->started)
        return APR12_ERR;
    if (frames == 0) {
        if (got)
            *got = 0;
        return APR12_OK;
    }
    if (!dst)
        return APR12_ERR;
    frame_bytes = (size_t)player->channels * (size_t)NLS_BYTES_PER_SAMPLE;
    if (frame_bytes == 0 || frames > SIZE_MAX / frame_bytes)
        return APR12_ERR_RANGE;
    if (player->sample > UINT64_MAX - frames)
        return APR12_ERR_RANGE;
    avail = 0;
    if (player->sample < player->sound_frames) {
        uint64_t left = player->sound_frames - player->sample;
        avail = left < frames ? (size_t)left : frames;
    }
    bytes = avail * frame_bytes;
    if (avail)
        memcpy(dst, player->pcm + player->sample * frame_bytes, bytes);
    if (avail < frames)
        memset(dst + bytes, 0, (frames - avail) * frame_bytes);
    player->sample += frames;
    if (got)
        *got = avail;
    return APR12_OK;
}

static int apr12_cycle(const APR12Player *player, uint64_t *out)
{
    uint64_t sum = 0;
    int i;

    for (i = 0; i < player->frames; i++) {
        uint32_t hold = apr12_hold_samples(player->delay_cs[i]);
        if (sum > UINT64_MAX - hold)
            return -1;
        sum += hold;
    }
    *out = sum;
    return 0;
}

static int apr12_frame_at(const APR12Player *player, uint64_t position)
{
    uint64_t acc = 0;
    int chosen = 0;
    int i;

    for (i = 0; i < player->frames; i++) {
        uint32_t hold = apr12_hold_samples(player->delay_cs[i]);

        if (acc <= position)
            chosen = i;
        acc += hold;
        if (acc > position)
            break;
    }
    return chosen;
}

int apr12_picture(const APR12Player *player, uint64_t sample,
                  int *frame, int *ended)
{
    uint64_t cycle;
    int forever;
    int plays;

    if (!player || player->frames < 1 || !player->delay_cs || !frame || !ended)
        return APR12_ERR;
    if (apr12_cycle(player, &cycle) != 0)
        return APR12_ERR_RANGE;
    forever = player->repeat == 0;
    plays = player->repeat < 0 ? 1 : player->repeat + 1;
    if (cycle == 0) {
        *frame = player->frames - 1;
        *ended = forever ? 0 : sample > 0;
        return APR12_OK;
    }
    if (!forever) {
        if ((uint64_t)plays > UINT64_MAX / cycle)
            return APR12_ERR_RANGE;
        if (sample >= cycle * (uint64_t)plays) {
            *frame = player->frames - 1;
            *ended = 1;
            return APR12_OK;
        }
        sample %= cycle;
    } else {
        sample %= cycle;
    }
    *frame = apr12_frame_at(player, sample);
    *ended = 0;
    return APR12_OK;
}

int apr12_stash(uint8_t *gif, size_t gif_len, size_t cap,
                const uint8_t *nls, size_t nls_len)
{
    (void)gif;
    (void)gif_len;
    (void)cap;
    (void)nls;
    (void)nls_len;
    return APR12_ERR_NO_CARRIER;
}

static int apr12_ext_is(const char *dot, const char *ext)
{
    size_t i;

    for (i = 0; ext[i]; i++) {
        char c = dot[1 + i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != ext[i])
            return 0;
    }
    return dot[1 + i] == '\0';
}

int apr12_name_pair(const char *picture, char *gif, size_t gif_cap,
                    char *nls, size_t nls_cap)
{
    const char *base;
    const char *dot;
    const char *scan;
    size_t stem;
    size_t glen;
    int keep_gif;

    if (!picture || !picture[0] || !gif || !nls)
        return APR12_ERR;
    if (picture[strlen(picture) - 1] == '/')
        return APR12_ERR;
    base = picture;
    for (scan = picture; *scan; scan++) {
        if (*scan == '/')
            base = scan + 1;
    }
    if (*base == '\0')
        return APR12_ERR;
    dot = NULL;
    for (scan = base; *scan; scan++) {
        if (*scan == '.')
            dot = scan;
    }
    if (!dot || dot == base || dot[1] == '\0')
        return APR12_ERR;
    stem = (size_t)(dot - picture);
    keep_gif = apr12_ext_is(dot, "gif");
    glen = keep_gif ? strlen(picture) : stem + 4;
    if (glen + 1 > gif_cap || stem + 4 + 1 > nls_cap)
        return APR12_ERR_RANGE;
    if (keep_gif) {
        memcpy(gif, picture, glen + 1);
    } else {
        memcpy(gif, picture, stem);
        memcpy(gif + stem, ".gif", 5);
    }
    memcpy(nls, picture, stem);
    memcpy(nls + stem, ".nls", 5);
    return APR12_OK;
}

static int apr12_file_is_v1(FILE *in)
{
    uint8_t header[NLS_HEADER_SIZE];
    NLSHeader parsed;
    struct stat st;
    off_t payload;
    int frame_bytes;

    if (fread(header, 1, NLS_HEADER_SIZE, in) != NLS_HEADER_SIZE)
        return -1;
    if (nls_parse_header(header, NLS_HEADER_SIZE, &parsed) != 0)
        return -1;
    if (parsed.version != NLS_VERSION)
        return -1;
    if (fstat(fileno(in), &st) != 0 || st.st_size < NLS_HEADER_SIZE)
        return -1;
    frame_bytes = nls_frame_bytes(parsed.channels);
    payload = st.st_size - NLS_HEADER_SIZE;
    if (frame_bytes <= 0 || payload % frame_bytes != 0)
        return -1;
    return 0;
}

int apr12_keep_soundtrack(const char *src_nls, const char *gif_path)
{
    char gif[4096];
    char dest[4096];
    char tmp[4096];
    FILE *in;
    struct stat src_st;
    struct stat dest_st;
    int fd = -1;
    char buf[8192];
    size_t n;

    if (!src_nls || !gif_path)
        return APR12_ERR;
    if (apr12_name_pair(gif_path, gif, sizeof gif, dest, sizeof dest) != 0)
        return APR12_ERR;
    if (strlen(dest) + sizeof ".apr12-XXXXXX" > sizeof tmp)
        return APR12_ERR_RANGE;
    in = fopen(src_nls, "rb");
    if (!in)
        return APR12_ERR_SOUND;
    if (apr12_file_is_v1(in) != 0) {
        fclose(in);
        return APR12_ERR_SOUND;
    }
    if (stat(src_nls, &src_st) != 0) {
        fclose(in);
        return APR12_ERR_SOUND;
    }
    if (stat(dest, &dest_st) == 0 &&
        src_st.st_dev == dest_st.st_dev && src_st.st_ino == dest_st.st_ino) {
        fclose(in);
        return APR12_OK;
    }
    memcpy(tmp, dest, strlen(dest) + 1);
    memcpy(tmp + strlen(dest), ".apr12-XXXXXX", sizeof ".apr12-XXXXXX");
    fd = mkstemp(tmp);
    if (fd < 0) {
        fclose(in);
        return APR12_ERR;
    }
    if (fseek(in, 0, SEEK_SET) != 0) {
        fclose(in);
        close(fd);
        remove(tmp);
        return APR12_ERR;
    }
    for (;;) {
        n = fread(buf, 1, sizeof buf, in);
        if (n > 0) {
            size_t off = 0;
            while (off < n) {
                ssize_t wrote = write(fd, buf + off, n - off);
                if (wrote <= 0) {
                    fclose(in);
                    close(fd);
                    remove(tmp);
                    return APR12_ERR;
                }
                off += (size_t)wrote;
            }
        }
        if (n < sizeof buf) {
            if (ferror(in)) {
                fclose(in);
                close(fd);
                remove(tmp);
                return APR12_ERR;
            }
            break;
        }
    }
    fclose(in);
    if (close(fd) != 0) {
        remove(tmp);
        return APR12_ERR;
    }
    if (rename(tmp, dest) != 0) {
        remove(tmp);
        return APR12_ERR;
    }
    return APR12_OK;
}
