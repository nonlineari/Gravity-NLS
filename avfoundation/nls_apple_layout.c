/* Gravity channel layouts as Core Audio layouts.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT
*/

#include "nls_apple_layout.h"

#include "nls_bytes.h"
#include "nls_component.h"

#include <stddef.h>
#include <string.h>

_Static_assert(NLS_TAG_USE_DESCRIPTIONS == kAudioChannelLayoutTag_UseChannelDescriptions,
               "descriptions tag");
_Static_assert(NLS_TAG_MONO == kAudioChannelLayoutTag_Mono, "mono tag");
_Static_assert(NLS_TAG_STEREO == kAudioChannelLayoutTag_Stereo, "stereo tag");
_Static_assert(NLS_TAG_MPEG_3_0_A == kAudioChannelLayoutTag_MPEG_3_0_A, "3.0 tag");
_Static_assert(NLS_TAG_WAVE_5_0_B == kAudioChannelLayoutTag_WAVE_5_0_B, "5.0 tag");
_Static_assert(NLS_TAG_WAVE_5_1_B == kAudioChannelLayoutTag_WAVE_5_1_B, "5.1 tag");
_Static_assert(NLS_TAG_WAVE_7_1 == kAudioChannelLayoutTag_WAVE_7_1, "7.1 tag");
_Static_assert(NLS_LABEL_LEFT == kAudioChannelLabel_Left, "left");
_Static_assert(NLS_LABEL_RIGHT == kAudioChannelLabel_Right, "right");
_Static_assert(NLS_LABEL_CENTER == kAudioChannelLabel_Center, "center");
_Static_assert(NLS_LABEL_LFE == kAudioChannelLabel_LFEScreen, "lfe");
_Static_assert(NLS_LABEL_LEFT_SURROUND == kAudioChannelLabel_LeftSurround, "left surround");
_Static_assert(NLS_LABEL_RIGHT_SURROUND == kAudioChannelLabel_RightSurround, "right surround");
_Static_assert(NLS_LABEL_CENTER_SURROUND == kAudioChannelLabel_CenterSurround, "back center");
_Static_assert(NLS_LABEL_REAR_LEFT == kAudioChannelLabel_RearSurroundLeft, "rear left");
_Static_assert(NLS_LABEL_REAR_RIGHT == kAudioChannelLabel_RearSurroundRight, "rear right");
_Static_assert(offsetof(AudioChannelLayout, mChannelDescriptions) == 12, "layout header");
_Static_assert(sizeof(AudioChannelDescription) == 20, "channel description");

UInt32 nls_channel_layout_size(int channels)
{
    const NLSLayout *layout = nls_layout_for_channels(channels);
    UInt32 header = (UInt32)offsetof(AudioChannelLayout, mChannelDescriptions);
    if (!layout)
        return 0;
    if (layout->tag != NLS_TAG_USE_DESCRIPTIONS)
        return header;
    return header + (UInt32)layout->nlabels * (UInt32)sizeof(AudioChannelDescription);
}

int nls_fill_channel_layout(int channels, AudioChannelLayout *dst, UInt32 *io_size)
{
    const NLSLayout *layout = nls_layout_for_channels(channels);
    UInt32 need;
    int i;

    if (!layout || !io_size)
        return -1;
    need = nls_channel_layout_size(channels);
    if (!dst) {
        *io_size = need;
        return 0;
    }
    if (*io_size < need) {
        *io_size = need;
        return -1;
    }
    memset(dst, 0, need);
    dst->mChannelLayoutTag = layout->tag;
    dst->mChannelBitmap = 0;
    dst->mNumberChannelDescriptions = 0;
    if (layout->tag == NLS_TAG_USE_DESCRIPTIONS) {
        dst->mNumberChannelDescriptions = (UInt32)layout->nlabels;
        for (i = 0; i < layout->nlabels; i++)
            dst->mChannelDescriptions[i].mChannelLabel = layout->labels[i];
    }
    *io_size = need;
    return 0;
}

int nls_layout_is_profile(const AudioChannelLayout *layout, int channels)
{
    const NLSLayout *spec = nls_layout_for_channels(channels);
    UInt32 i;

    if (!layout || !spec || layout->mChannelBitmap != 0)
        return 0;
    if (layout->mChannelLayoutTag == kAudioChannelLayoutTag_UseChannelDescriptions) {
        if (layout->mNumberChannelDescriptions != (UInt32)channels)
            return 0;
        for (i = 0; i < (UInt32)channels; i++) {
            if (layout->mChannelDescriptions[i].mChannelLabel != spec->labels[i])
                return 0;
        }
        return 1;
    }
    return layout->mChannelLayoutTag == spec->tag
        && layout->mNumberChannelDescriptions == 0;
}

int nls_layout_profile_channels(const AudioChannelLayout *layout, int *channels)
{
    int count;

    if (!layout || !channels)
        return -1;
    if (layout->mChannelLayoutTag == kAudioChannelLayoutTag_UseChannelDescriptions)
        count = (int)layout->mNumberChannelDescriptions;
    else
        count = (int)(layout->mChannelLayoutTag & 0xFFFFu);
    if (!nls_layout_is_profile(layout, count))
        return -1;
    *channels = count;
    return 0;
}

AudioStreamBasicDescription nls_profile_asbd(int codec_format, int channels)
{
    AudioStreamBasicDescription asbd;
    UInt32 bytes;

    memset(&asbd, 0, sizeof asbd);
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS)
        return asbd;
    bytes = (UInt32)channels * (UInt32)NLS_BYTES_PER_SAMPLE;
    asbd.mSampleRate = (Float64)NLS_SAMPLE_RATE;
    asbd.mFormatID = codec_format ? (AudioFormatID)NLS_FORMAT_ID : kAudioFormatLinearPCM;
    asbd.mFormatFlags = codec_format
        ? 0
        : (kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked);
    asbd.mBytesPerPacket = bytes;
    asbd.mFramesPerPacket = 1;
    asbd.mBytesPerFrame = bytes;
    asbd.mChannelsPerFrame = (UInt32)channels;
    asbd.mBitsPerChannel = 24;
    return asbd;
}
