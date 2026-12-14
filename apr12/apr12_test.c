/* APR12: the GIF is the picture, the sibling .nls is the soundtrack.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT
*/

#include "apr12.h"
#include "nls_bytes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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
    if (size > 0 && memcmp(got, want, size) != 0) {
        fprintf(stderr, "fail: %s\n", message);
        failures++;
    }
}

typedef struct Buf {
    uint8_t data[4096];
    size_t len;
} Buf;

static void b_u8(Buf *b, unsigned value)
{
    b->data[b->len++] = (uint8_t)value;
}

static void b_u16(Buf *b, unsigned value)
{
    b_u8(b, value);
    b_u8(b, value >> 8);
}

static void b_bytes(Buf *b, const void *raw, size_t n)
{
    memcpy(b->data + b->len, raw, n);
    b->len += n;
}

static void b_screen(Buf *b, const char *sig)
{
    b_bytes(b, sig, 6);
    b_u16(b, 1);
    b_u16(b, 1);
    b_u8(b, 0x80);
    b_u8(b, 0);
    b_u8(b, 0);
    b_bytes(b, "\x00\x00\x00\xff\xff\xff", 6);
}

static void b_image(Buf *b, unsigned delay_cs)
{
    b_u8(b, 0x21);
    b_u8(b, 0xF9);
    b_u8(b, 4);
    b_u8(b, 0);
    b_u16(b, delay_cs);
    b_u8(b, 0);
    b_u8(b, 0);
    b_u8(b, 0x2C);
    b_u16(b, 0);
    b_u16(b, 0);
    b_u16(b, 1);
    b_u16(b, 1);
    b_u8(b, 0);
    b_bytes(b, "\x02\x02\x4c\x01\x00", 5);
}

static void b_stashes(Buf *b)
{
    static const uint8_t mono[16] = {
        0x4e, 0x4c, 0x53, 0x43, 0x01, 0x01, 0x00, 0x00,
        0x80, 0xbb, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    uint8_t block[255];

    b_u8(b, 0x21);
    b_u8(b, 0xFE);
    b_u8(b, 2);
    b_bytes(b, "NL", 2);
    b_u8(b, 2);
    b_bytes(b, "SC", 2);
    b_u8(b, 0);

    b_u8(b, 0x21);
    b_u8(b, 0xFE);
    b_u8(b, 16);
    b_bytes(b, mono, 16);
    b_u8(b, 0);

    memset(block, 0x11, sizeof block);
    b_u8(b, 0x21);
    b_u8(b, 0xFF);
    b_u8(b, 11);
    b_bytes(b, "NLSC\0\0\0\0AUD", 11);
    b_u8(b, 255);
    b_bytes(b, block, 255);
    b_u8(b, 0);
}

static void b_netscape(Buf *b, unsigned count)
{
    b_u8(b, 0x21);
    b_u8(b, 0xFF);
    b_u8(b, 11);
    b_bytes(b, "NETSCAPE2.0", 11);
    b_u8(b, 3);
    b_u8(b, 1);
    b_u16(b, count);
    b_u8(b, 0);
}

static void build_gif89(Buf *b, int loop, int stash)
{
    memset(b, 0, sizeof *b);
    b_screen(b, "GIF89a");
    if (stash)
        b_stashes(b);
    if (loop >= 0)
        b_netscape(b, (unsigned)loop);
    b_image(b, 10);
    b_image(b, 20);
    b_u8(b, 0x3B);
}

static void build_gif87(Buf *b)
{
    memset(b, 0, sizeof *b);
    b_screen(b, "GIF87a");
    b_u8(b, 0x2C);
    b_u16(b, 0);
    b_u16(b, 0);
    b_u16(b, 1);
    b_u16(b, 1);
    b_u8(b, 0);
    b_bytes(b, "\x02\x02\x4c\x01\x00", 5);
    b_u8(b, 0x3B);
}

static size_t stereo_nls(uint8_t *dst)
{
    static const int32_t samples[] = { 256, -256, 512, -512 };
    nls_pack_header(2, dst);
    nls_s32_to_s24le(samples, dst + NLS_HEADER_SIZE, 4);
    return NLS_HEADER_SIZE + 12;
}

static void check_clock(void)
{
    Buf gif;
    uint8_t nls[NLS_HEADER_SIZE + 12];
    uint8_t pulled[12];
    uint8_t silence[6];
    APR12Player player;
    size_t nls_len;
    size_t got = 99;
    int frame = -1;
    int ended = -1;
    static const uint8_t want[] = {
        0x01, 0x00, 0x00, 0xff, 0xff, 0xff,
        0x02, 0x00, 0x00, 0xfe, 0xff, 0xff
    };

    expect(strcmp(apr12_codename(), "APR12") == 0, "codename");
    expect(APR12_GIF_CARRIES_AUDIO == 0, "gif carries no audio");
    expect(APR12_SUBBLOCK_MAX == 255, "sub-block cap");
    expect(apr12_hold_samples(0) == 0, "zero hold");
    expect(apr12_hold_samples(1) == 480, "one centisecond");
    expect(apr12_hold_samples(10) == 4800, "ten centiseconds");

    build_gif89(&gif, 0, 1);
    nls_len = stereo_nls(nls);
    memset(&player, 0, sizeof player);
    expect(apr12_open(&player, gif.data, gif.len, nls, nls_len) == APR12_OK, "open");
    expect(player.version == 89, "gif89");
    expect(player.frames == 2, "two frames");
    expect(player.repeat == 0, "loop forever");
    expect(player.delay_cs && player.delay_cs[0] == 10, "first hold");
    expect(player.delay_cs && player.delay_cs[1] == 20, "second hold");
    expect(player.channels == 2, "sibling stereo, not the mono stash");
    expect(player.sample_rate == 48000, "sample clock");
    expect(player.sound_frames == 2, "two pcm frames");
    expect(player.foreign_comments == 2, "comments skipped");
    expect(player.foreign_applications == 1, "foreign application skipped");
    expect(player.private_stashes == 3, "nlsc stashes are not the soundtrack");
    expect(player.started == 0, "not started");
    expect(apr12_pull(&player, pulled, 1, &got) == APR12_ERR, "pull before start");

    apr12_start(&player);
    expect(player.sample == 0 && player.started == 1, "start at zero");
    expect(apr12_picture(&player, player.sample, &frame, &ended) == APR12_OK, "picture");
    expect(frame == 0 && ended == 0, "frame 0 with the first samples");
    expect(apr12_pull(&player, pulled, 2, &got) == APR12_OK, "pull both frames");
    expect(got == 2 && player.sample == 2, "clock advanced with the pcm");
    expect_bytes(pulled, want, 12, "pcm bytes");

    expect(apr12_seek(&player, 4799) == APR12_OK, "seek inside first hold");
    expect(apr12_picture(&player, player.sample, &frame, &ended) == APR12_OK, "still first");
    expect(frame == 0 && ended == 0, "frame 0 at 4799");
    expect(apr12_seek(&player, 4800) == APR12_OK, "seek to second hold");
    expect(apr12_picture(&player, player.sample, &frame, &ended) == APR12_OK, "second");
    expect(frame == 1 && ended == 0, "frame 1 at 4800");
    memset(silence, 0x5a, sizeof silence);
    got = 7;
    expect(apr12_pull(&player, silence, 1, &got) == APR12_OK, "pull past soundtrack");
    expect(got == 0 && player.sample == 4801, "picture clock continues");
    expect(silence[0] == 0 && silence[5] == 0, "silence after the sibling ends");

    expect(apr12_picture(&player, 14399, &frame, &ended) == APR12_OK, "end of cycle");
    expect(frame == 1 && ended == 0, "frame 1 at 14399");
    expect(apr12_picture(&player, 14400, &frame, &ended) == APR12_OK, "wrap");
    expect(frame == 0 && ended == 0, "forever restarts at frame 0");
    apr12_close(&player);
}

static void check_repeat_once(void)
{
    Buf gif;
    uint8_t nls[NLS_HEADER_SIZE + 12];
    APR12Player player;
    int frame = -1;
    int ended = -1;

    build_gif89(&gif, 1, 0);
    memset(&player, 0, sizeof player);
    expect(apr12_open(&player, gif.data, gif.len, nls, stereo_nls(nls)) == APR12_OK,
           "open one repeat");
    expect(player.repeat == 1, "one extra pass");
    expect(player.private_stashes == 0, "no stash");
    expect(apr12_picture(&player, 14400, &frame, &ended) == APR12_OK, "second pass");
    expect(frame == 0 && ended == 0, "frame 0 of the repeat");
    expect(apr12_picture(&player, 28799, &frame, &ended) == APR12_OK, "last sample");
    expect(frame == 1 && ended == 0, "frame 1 still running");
    expect(apr12_picture(&player, 28800, &frame, &ended) == APR12_OK, "programme over");
    expect(frame == 1 && ended == 1, "last frame remains");
    apr12_close(&player);

    build_gif87(&gif);
    memset(&player, 0, sizeof player);
    expect(apr12_open(&player, gif.data, gif.len, nls, stereo_nls(nls)) == APR12_OK,
           "open gif87");
    expect(player.version == 87 && player.frames == 1, "still");
    expect(player.repeat == -1 && player.delay_cs[0] == 0, "no timing extension");
    apr12_start(&player);
    expect(apr12_seek(&player, 1) == APR12_OK, "seek the still");
    expect(apr12_picture(&player, player.sample, &frame, &ended) == APR12_OK, "still picture");
    expect(frame == 0 && ended == 1, "delay 0 does not hold");
    expect(apr12_pull(&player, nls, 1, NULL) == APR12_OK, "second pcm frame");
    expect(player.sample == 2, "shared index");
    apr12_close(&player);
}

static void check_rejects(void)
{
    Buf gif;
    uint8_t nls[NLS_HEADER_SIZE + 12];
    uint8_t copy[4200];
    uint8_t v2[NLS_HEADER_V2_SIZE];
    NLSHeader header;
    APR12Player player;
    size_t nls_len;
    size_t i;

    build_gif89(&gif, 0, 1);
    nls_len = stereo_nls(nls);
    memcpy(copy, gif.data, gif.len);
    for (i = gif.len; i < gif.len + 32; i++)
        copy[i] = 0xA5;
    expect(apr12_stash(copy, gif.len, gif.len + 32, nls, nls_len) == APR12_ERR_NO_CARRIER,
           "stash refused");
    expect(memcmp(copy, gif.data, gif.len) == 0, "gif unchanged");
    expect(copy[gif.len] == 0xA5 && copy[gif.len + 31] == 0xA5, "cap untouched");

    memset(&player, 0, sizeof player);
    expect(apr12_open(&player, gif.data, 10, nls, nls_len) == APR12_ERR_PICTURE,
           "short gif");
    expect(player.frames == 0 && player.delay_cs == NULL, "picture failure clears");
    expect(apr12_open(&player, (const uint8_t *)"GIF89a", 6, nls, nls_len) == APR12_ERR_PICTURE,
           "header only");
    gif.data[gif.len - 1] = 0x00;
    expect(apr12_open(&player, gif.data, gif.len, nls, nls_len) == APR12_ERR_PICTURE,
           "missing trailer");
    build_gif89(&gif, -1, 0);
    expect(apr12_open(&player, gif.data, gif.len, (const uint8_t *)"WAVE", 4) == APR12_ERR_SOUND,
           "wave is not the sibling");
    expect(player.delay_cs == NULL, "sound failure clears the picture");

    memset(&header, 0, sizeof header);
    header.version = NLS_VERSION_FLOAT;
    header.channels = 1;
    header.class_id = NLS_CLASS_NONLOSS;
    header.sample_rate = 48000.0f;
    expect(nls_pack_header_v2(&header, v2) == 0, "pack v2");
    expect(apr12_open(&player, gif.data, gif.len, v2, sizeof v2) == APR12_ERR_SOUND,
           "version 2 is not this soundtrack");

    nls[nls_len - 1] = 0;
    nls_len -= 1;
    expect(apr12_open(&player, gif.data, gif.len, nls, nls_len) == APR12_ERR_SOUND,
           "partial pcm frame");
}

static void check_names(void)
{
    char gif[64];
    char nls[64];
    char tiny[8];

    expect(apr12_name_pair("something.mp4", gif, sizeof gif, nls, sizeof nls) == APR12_OK,
           "mp4 pair");
    expect(strcmp(gif, "something.gif") == 0, "gif name");
    expect(strcmp(nls, "something.nls") == 0, "nls name");
    expect(apr12_name_pair("/home/nls/clip.MP4", gif, sizeof gif, nls, sizeof nls) == APR12_OK,
           "directory pair");
    expect(strcmp(gif, "/home/nls/clip.gif") == 0, "gif stem");
    expect(strcmp(nls, "/home/nls/clip.nls") == 0, "nls stem");
    expect(apr12_name_pair("Dir/Name.GIF", gif, sizeof gif, nls, sizeof nls) == APR12_OK,
           "gif kept");
    expect(strcmp(gif, "Dir/Name.GIF") == 0, "gif spelling");
    expect(strcmp(nls, "Dir/Name.nls") == 0, "nls beside gif");
    expect(apr12_name_pair("archive.tar.mp4", gif, sizeof gif, nls, sizeof nls) == APR12_OK,
           "inner dot");
    expect(strcmp(gif, "archive.tar.gif") == 0 && strcmp(nls, "archive.tar.nls") == 0,
           "last extension");
    expect(apr12_name_pair("", gif, sizeof gif, nls, sizeof nls) == APR12_ERR, "empty");
    expect(apr12_name_pair("dir/", gif, sizeof gif, nls, sizeof nls) == APR12_ERR, "slash");
    expect(apr12_name_pair(".mp4", gif, sizeof gif, nls, sizeof nls) == APR12_ERR, "dotfile");
    expect(apr12_name_pair("noext", gif, sizeof gif, nls, sizeof nls) == APR12_ERR, "no ext");
    expect(apr12_name_pair("something.mp4", tiny, sizeof tiny, nls, sizeof nls) == APR12_ERR_RANGE,
           "short buffer");
}

static int write_all(const char *path, const void *data, size_t len)
{
    FILE *out = fopen(path, "wb");
    if (!out)
        return -1;
    if (fwrite(data, 1, len, out) != len) {
        fclose(out);
        return -1;
    }
    return fclose(out) == 0 ? 0 : -1;
}

static int read_all(const char *path, uint8_t *dst, size_t cap, size_t *len)
{
    FILE *in = fopen(path, "rb");
    size_t n;
    if (!in)
        return -1;
    n = fread(dst, 1, cap, in);
    fclose(in);
    *len = n;
    return 0;
}

static void check_keep(void)
{
    char dir_a[] = "/tmp/apr12-a-XXXXXX";
    char dir_b[] = "/tmp/apr12-b-XXXXXX";
    char src[160];
    char gif_src[160];
    char gif_dst[160];
    char nls_dst[160];
    char named_gif[160];
    char named_nls[160];
    uint8_t nls[NLS_HEADER_SIZE + 12];
    uint8_t gif_bytes[64];
    uint8_t got[64];
    uint8_t v2[NLS_HEADER_V2_SIZE];
    NLSHeader header;
    size_t nls_len;
    size_t gif_len;
    size_t got_len = 0;
    Buf picture;

    if (!mkdtemp(dir_a) || !mkdtemp(dir_b)) {
        expect(0, "temp dirs");
        return;
    }
    nls_len = stereo_nls(nls);
    build_gif87(&picture);
    gif_len = picture.len < sizeof gif_bytes ? picture.len : sizeof gif_bytes;
    memcpy(gif_bytes, picture.data, gif_len);

    snprintf(src, sizeof src, "%s/clip.nls", dir_a);
    snprintf(gif_src, sizeof gif_src, "%s/clip.gif", dir_a);
    snprintf(gif_dst, sizeof gif_dst, "%s/clip.gif", dir_b);
    snprintf(nls_dst, sizeof nls_dst, "%s/clip.nls", dir_b);
    expect(write_all(src, nls, nls_len) == 0, "write source nls");
    expect(write_all(gif_dst, gif_bytes, gif_len) == 0, "write dest gif");

    expect(apr12_name_pair(gif_dst, named_gif, sizeof named_gif,
                           named_nls, sizeof named_nls) == APR12_OK, "dest names");
    expect(strcmp(named_nls, nls_dst) == 0, "sibling of the gif");
    expect(apr12_keep_soundtrack(src, gif_dst) == APR12_OK, "keep beside gif");
    expect(read_all(nls_dst, got, sizeof got, &got_len) == 0, "read sibling");
    expect(got_len == nls_len, "sibling length");
    expect_bytes(got, nls, nls_len, "sibling bytes");
    expect(read_all(gif_dst, got, sizeof got, &got_len) == 0, "reread gif");
    expect(got_len == gif_len, "gif length");
    expect_bytes(got, gif_bytes, gif_len, "gif bytes stayed the picture");

    expect(apr12_keep_soundtrack(src, gif_src) == APR12_OK, "same file");
    expect(read_all(src, got, sizeof got, &got_len) == 0, "source remains");
    expect(got_len == nls_len && memcmp(got, nls, nls_len) == 0, "source bytes");

    memset(&header, 0, sizeof header);
    header.version = NLS_VERSION_FLOAT;
    header.channels = 2;
    header.class_id = NLS_CLASS_NONLOSS;
    header.sample_rate = 48000.0f;
    expect(nls_pack_header_v2(&header, v2) == 0, "v2 header");
    expect(write_all(src, v2, sizeof v2) == 0, "overwrite with v2");
    snprintf(gif_dst, sizeof gif_dst, "%s/other.gif", dir_b);
    expect(apr12_keep_soundtrack(src, gif_dst) == APR12_ERR_SOUND, "v2 not kept");
    snprintf(nls_dst, sizeof nls_dst, "%s/other.nls", dir_b);
    expect(read_all(nls_dst, got, sizeof got, &got_len) != 0, "v2 wrote no sibling");

    remove(src);
    snprintf(src, sizeof src, "%s/clip.nls", dir_a);
    remove(src);
    snprintf(gif_src, sizeof gif_src, "%s/clip.gif", dir_a);
    remove(gif_src);
    snprintf(gif_dst, sizeof gif_dst, "%s/clip.gif", dir_b);
    remove(gif_dst);
    snprintf(nls_dst, sizeof nls_dst, "%s/clip.nls", dir_b);
    remove(nls_dst);
    rmdir(dir_a);
    rmdir(dir_b);
}

int main(void)
{
    check_clock();
    check_repeat_once();
    check_rejects();
    check_names();
    check_keep();
    if (failures) {
        fprintf(stderr, "apr12: %d failed\n", failures);
        return 1;
    }
    printf("apr12 checks passed\n");
    return 0;
}
