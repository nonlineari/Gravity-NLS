/* Read and write one .nls catalog file as an AVAudioPCMBuffer.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT
*/

#import "NLSAudioFile.h"

#include "nls_apple_layout.h"
#include "nls_bytes.h"

NSString * const NLSAudioErrorDomain = @"org.nlsresearch.nls-codec";

static void NLSSetError(NSError **error, NSInteger code, NSString *message)
{
    if (error)
        *error = [NSError errorWithDomain:NLSAudioErrorDomain
                                      code:code
                                  userInfo:@{ NSLocalizedDescriptionKey: message }];
}

@implementation NLSAudioFile

+ (AudioStreamBasicDescription)packedFormatWithChannels:(AVAudioChannelCount)channels
                                              sampleRate:(double)sampleRate
{
    AudioStreamBasicDescription format = nls_profile_asbd(0, (int)channels);
    format.mSampleRate = sampleRate;
    return format;
}

+ (nullable AVAudioChannelLayout *)layoutForChannels:(int)channels
{
    UInt32 size = 0;
    AudioChannelLayout *layout;
    AVAudioChannelLayout *object;
    if (nls_fill_channel_layout(channels, NULL, &size) != 0 || size == 0)
        return nil;
    layout = calloc(1, size);
    if (!layout)
        return nil;
    if (nls_fill_channel_layout(channels, layout, &size) != 0) {
        free(layout);
        return nil;
    }
    object = [[AVAudioChannelLayout alloc] initWithLayout:layout];
    free(layout);
    return object;
}

+ (nullable AVAudioPCMBuffer *)bufferWithContentsOfURL:(NSURL *)url
                                                 error:(NSError **)error
{
    NSData *data;
    NLSHeader header;
    int32_t *pcm = NULL;
    size_t frames = 0;
    AVAudioChannelLayout *layout;
    AVAudioFormat *format;
    AVAudioPCMBuffer *buffer;
    float *planes[NLS_MAX_CHANNELS];
    int ch;
    uint8_t packed[NLS_MAX_CHANNELS * NLS_BYTES_PER_SAMPLE];

    if (!url) {
        NLSSetError(error, 2, @"NLS Codec needs a file URL.");
        return nil;
    }
    data = [NSData dataWithContentsOfURL:url options:0 error:error];
    if (!data)
        return nil;
    if (nls_file_decode(data.bytes, data.length, &header, &pcm, &frames) != 0) {
        NLSSetError(error, 1, @"NLS Codec could not read that file.");
        return nil;
    }
    layout = [self layoutForChannels:header.channels];
    format = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatFloat32
                                              sampleRate:header.sample_rate
                                             interleaved:NO
                                           channelLayout:layout];
    if (!format) {
        free(pcm);
        NLSSetError(error, 2, @"NLS Codec could not build the float buffer.");
        return nil;
    }
    buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format
                                            frameCapacity:(AVAudioFrameCount)(frames > 0 ? frames : 1)];
    if (!buffer) {
        free(pcm);
        NLSSetError(error, 2, @"NLS Codec could not build the float buffer.");
        return nil;
    }
    buffer.frameLength = (AVAudioFrameCount)frames;
    if (frames > 0) {
        size_t frame;
        for (ch = 0; ch < header.channels; ch++)
            planes[ch] = buffer.floatChannelData[ch];
        for (frame = 0; frame < frames; frame++) {
            nls_s32_to_s24le(pcm + frame * (size_t)header.channels, packed,
                             (size_t)header.channels);
            nls_s24le_to_f32_planar(packed, planes, header.channels, 1);
            for (ch = 0; ch < header.channels; ch++)
                planes[ch]++;
        }
    }
    free(pcm);
    return buffer;
}

+ (BOOL)writeBuffer:(AVAudioPCMBuffer *)buffer
              toURL:(NSURL *)url
              class:(NLSAudioClass)audioClass
           parseBit:(unsigned)parseBit
            quantum:(float)quantum
              error:(NSError **)error
{
    AVAudioFormat *format;
    int channels;
    size_t frames, i;
    int32_t *pcm = NULL;
    uint8_t *file = NULL;
    size_t file_bytes = 0;
    NSData *data;
    const float *planes[NLS_MAX_CHANNELS];

    if (!buffer || !url) {
        NLSSetError(error, 2, @"NLS Codec needs a buffer and a URL.");
        return NO;
    }
    format = buffer.format;
    if (format.commonFormat != AVAudioPCMFormatFloat32 || format.sampleRate < 1.0 ||
        format.sampleRate > NLS_RATE_MAX) {
        NLSSetError(error, 2, @"NLS Codec writes float32 at a floating sample rate.");
        return NO;
    }
    channels = (int)format.channelCount;
    if (channels < NLS_MIN_CHANNELS || channels > NLS_MAX_CHANNELS) {
        NLSSetError(error, 2, @"NLS Codec speaker count stays from 1 to 8.");
        return NO;
    }
    if (format.channelLayout &&
        !nls_layout_is_profile(format.channelLayout.layout, channels)) {
        NLSSetError(error, 3, @"NLS Codec layout is outside the Gravity set.");
        return NO;
    }
    if (!nls_parse_bit_ok(parseBit)) {
        NLSSetError(error, 2, @"NLS Codec parse-bit channel stops at 2084.");
        return NO;
    }
    frames = buffer.frameLength;
    if (frames == 0) {
        NLSSetError(error, 2, @"NLS Codec needs at least one frame.");
        return NO;
    }
    pcm = calloc(frames * (size_t)channels, sizeof *pcm);
    if (!pcm) {
        NLSSetError(error, 2, @"NLS Codec could not store the samples.");
        return NO;
    }
    if (buffer.floatChannelData) {
        uint8_t *cursor = (uint8_t *)calloc(frames * (size_t)channels * 3, 1);
        if (!cursor) {
            free(pcm);
            NLSSetError(error, 2, @"NLS Codec could not store the samples.");
            return NO;
        }
        for (i = 0; i < (size_t)channels; i++)
            planes[i] = buffer.floatChannelData[i];
        nls_f32_planar_to_s24le(planes, channels, frames, cursor);
        nls_s24le_to_s32(cursor, pcm, frames * (size_t)channels);
        free(cursor);
    } else {
        const float *interleaved = buffer.audioBufferList->mBuffers[0].mData;
        uint8_t *cursor = (uint8_t *)calloc(frames * (size_t)channels * 3, 1);
        if (!cursor || !interleaved) {
            free(cursor);
            free(pcm);
            NLSSetError(error, 2, @"NLS Codec could not read the float samples.");
            return NO;
        }
        nls_f32_to_s24le(interleaved, cursor, frames * (size_t)channels);
        nls_s24le_to_s32(cursor, pcm, frames * (size_t)channels);
        free(cursor);
    }
    if (nls_file_encode((int)audioClass, channels, (float)format.sampleRate, quantum,
                        parseBit, pcm, frames, &file, &file_bytes) != 0) {
        free(pcm);
        NLSSetError(error, 1, @"NLS Codec could not encode that buffer.");
        return NO;
    }
    free(pcm);
    data = [NSData dataWithBytesNoCopy:file length:file_bytes freeWhenDone:YES];
    if (![data writeToURL:url options:NSDataWritingAtomic error:error])
        return NO;
    return YES;
}

@end
