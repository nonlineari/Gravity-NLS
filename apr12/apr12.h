/* APR12 — palette GIF beside an NLS Codec soundtrack.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT

   GIF89a is the picture: frames, a centisecond hold on each frame, and
   the Netscape loop extension. It has no sample clock and no codec slot.
   The soundtrack is the sibling elementary file, name.gif and name.nls.
   The shared clock is 48 kHz. One centisecond of hold is 480 samples.

   Comment and application blocks stay in the GIF grammar. A sub-block
   is at most 255 bytes. Those bytes are not samples. apr12_stash writes
   nothing.
*/

#ifndef APR12_H
#define APR12_H

#include <stddef.h>
#include <stdint.h>

#define APR12_CODENAME           "APR12"
#define APR12_GIF_CARRIES_AUDIO  0
#define APR12_SUBBLOCK_MAX       255
#define APR12_MAX_FRAMES         4096

#define APR12_OK                 0
#define APR12_ERR                (-1)
#define APR12_ERR_NO_CARRIER     (-2)
#define APR12_ERR_PICTURE        (-3)
#define APR12_ERR_SOUND          (-4)
#define APR12_ERR_RANGE          (-5)

/* repeat: -1 play once (no Netscape extension), 0 forever, N extra passes. */
typedef struct APR12Player {
    int width;
    int height;
    int version;
    int frames;
    int repeat;
    int channels;
    int sample_rate;
    uint64_t sound_frames;
    uint64_t sample;
    int started;
    int foreign_comments;
    int foreign_applications;
    int private_stashes;
    uint16_t *delay_cs;
    const uint8_t *pcm;
} APR12Player;

const char *apr12_codename(void);

/* GIF hold, expressed on the NLS sample clock. */
uint32_t apr12_hold_samples(uint16_t delay_cs);

/* gif and nls must outlive the player. nls is version 1.
   On failure the player is closed and zeroed. */
int apr12_open(APR12Player *player, const uint8_t *gif, size_t gif_len,
               const uint8_t *nls, size_t nls_len);
void apr12_close(APR12Player *player);

/* Sample 0 is frame 0's interval and PCM frame 0. */
void apr12_start(APR12Player *player);
int apr12_seek(APR12Player *player, uint64_t sample);

/* Interleaved pcm_s24le at the current sample. Past the soundtrack,
   the rest of dst is silence and *got is the real frame count.
   The clock advances by frames either way. */
int apr12_pull(APR12Player *player, uint8_t *dst, size_t frames, size_t *got);

/* Picture frame that covers this sample. Past a finite programme the
   last frame remains and *ended is 1. */
int apr12_picture(const APR12Player *player, uint64_t sample,
                  int *frame, int *ended);

/* Refuses to place NLSC bytes in a GIF comment or application block. */
int apr12_stash(uint8_t *gif, size_t gif_len, size_t cap,
                const uint8_t *nls, size_t nls_len);

/* something.mp4 → something.gif and something.nls. An existing .gif
   name is kept as the picture path. */
int apr12_name_pair(const char *picture, char *gif, size_t gif_cap,
                    char *nls, size_t nls_cap);

/* Copy the version-1 elementary file to the sibling of gif_path.
   The GIF bytes are not opened. The same file is left in place. */
int apr12_keep_soundtrack(const char *src_nls, const char *gif_path);

#endif /* APR12_H */
