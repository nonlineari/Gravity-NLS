/* NLS Codec AudioComponent. Encoder and decoder.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT

   Subtype NLSC, manufacturer nlsr, types adec and aenc.
   The cookie is the 16-byte header. The payload is the samples.
   Version 1 is nonloss at 48000. Version 2 is lossy, lossless, or
   nonloss at a floating sample rate.
*/

#include "nls_component.h"

#include "nls_apple_layout.h"
#include "nls_bytes.h"
#include "nls_stream.h"

#include <CoreFoundation/CoreFoundation.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(NLS_PRODUCE_FAILURE == kAudioCodecProduceOutputPacketFailure, "failure");
_Static_assert(NLS_PRODUCE_SUCCESS == kAudioCodecProduceOutputPacketSuccess, "success");
_Static_assert(NLS_PRODUCE_HAS_MORE == kAudioCodecProduceOutputPacketSuccessHasMore, "more");
_Static_assert(NLS_PRODUCE_NEEDS_MORE == kAudioCodecProduceOutputPacketNeedsMoreInputData, "needs");
_Static_assert(NLS_PRODUCE_EOF == kAudioCodecProduceOutputPacketAtEOF, "eof");

struct NLSInstance {
    AudioComponentPlugInInterface interface;
    AudioComponentInstance component_instance;
    int encoder;
    int initialized;
    int has_input;
    int has_output;
    int has_cookie;
    int stream_ready;
    NLSHeader header;
    NLSCoder coder;
    NLSStream stream;
    AudioStreamBasicDescription input_format;
    AudioStreamBasicDescription output_format;
    uint8_t cookie[NLS_HEADER_V2_SIZE];
};

typedef struct NLSInstance NLSInstance;

_Static_assert(offsetof(NLSInstance, interface) == 0, "self is the interface");

static int nls_payload_is_input(const NLSInstance *self)
{
    return !self->encoder;
}

static UInt32 nls_pcm_frame_bytes(const NLSHeader *header)
{
    return (UInt32)header->channels * (UInt32)NLS_BYTES_PER_SAMPLE;
}

static UInt32 nls_codec_frame_bytes(const NLSHeader *header)
{
    return (UInt32)nls_payload_frame_bytes(header);
}

static AudioStreamBasicDescription nls_pcm_format(const NLSHeader *header)
{
    AudioStreamBasicDescription asbd = nls_profile_asbd(0, header->channels);
    asbd.mSampleRate = header->sample_rate;
    return asbd;
}

static AudioStreamBasicDescription nls_codec_format(const NLSHeader *header)
{
    AudioStreamBasicDescription asbd = nls_profile_asbd(1, header->channels);
    UInt32 bytes = nls_codec_frame_bytes(header);
    asbd.mSampleRate = header->sample_rate;
    asbd.mBytesPerPacket = bytes;
    asbd.mBytesPerFrame = bytes;
    asbd.mBitsPerChannel = header->channels ? (bytes / (UInt32)header->channels) * 8u : 24u;
    return asbd;
}

static OSStatus nls_store_cookie(NLSInstance *self)
{
    int packed;
    if (self->header.version == NLS_VERSION)
        packed = nls_pack_header(self->header.channels, self->cookie);
    else
        packed = nls_pack_header_v2(&self->header, self->cookie);
    if (packed != 0)
        return kAudioCodecUnsupportedFormatError;
    self->has_cookie = 1;
    return noErr;
}

static OSStatus nls_use_header(NLSInstance *self, const NLSHeader *header)
{
    self->header = *header;
    if (self->header.channels < 1)
        return kAudioCodecStateError;
    if (nls_coder_init(&self->coder, &self->header) != 0)
        return kAudioCodecUnsupportedFormatError;
    self->input_format = nls_payload_is_input(self)
        ? nls_codec_format(&self->header) : nls_pcm_format(&self->header);
    self->output_format = nls_payload_is_input(self)
        ? nls_pcm_format(&self->header) : nls_codec_format(&self->header);
    self->has_input = 1;
    self->has_output = 1;
    return nls_store_cookie(self);
}

static OSStatus nls_open(void *self, AudioComponentInstance instance)
{
    NLSInstance *codec = self;
    codec->component_instance = instance;
    return noErr;
}

static OSStatus nls_close(void *self)
{
    NLSInstance *codec = self;
    nls_stream_free(&codec->stream);
    free(codec);
    return noErr;
}

static OSStatus nls_get_property_info(void *self, AudioCodecPropertyID property,
                                      UInt32 *out_size, Boolean *out_writable)
{
    NLSInstance *codec = self;
    UInt32 size = 0;
    Boolean writable = false;
    if (!codec)
        return kAudio_ParamError;
    switch (property) {
    case kAudioCodecPropertySupportedInputFormats:
    case kAudioCodecPropertySupportedOutputFormats:
        size = 8 * sizeof(AudioStreamBasicDescription);
        break;
    case kAudioCodecPropertyAvailableInputSampleRates:
    case kAudioCodecPropertyAvailableOutputSampleRates:
        size = sizeof(AudioValueRange);
        break;
    case kAudioCodecPropertyAvailableNumberChannels:
        size = 8 * sizeof(UInt32);
        break;
    case kAudioCodecPropertyAvailableInputChannelLayoutTags:
    case kAudioCodecPropertyAvailableOutputChannelLayoutTags:
        size = 6 * sizeof(AudioChannelLayoutTag);
        break;
    case kAudioCodecPropertyCurrentInputFormat:
    case kAudioCodecPropertyCurrentOutputFormat:
        size = sizeof(AudioStreamBasicDescription);
        writable = !codec->initialized;
        break;
    case kAudioCodecPropertyMagicCookie:
        size = NLS_HEADER_V2_SIZE;
        writable = !codec->initialized;
        break;
    case kAudioCodecPropertyCurrentInputSampleRate:
    case kAudioCodecPropertyCurrentOutputSampleRate:
        size = sizeof(Float64);
        writable = !codec->initialized;
        break;
    case kAudioCodecPropertyCurrentInputChannelLayout:
    case kAudioCodecPropertyCurrentOutputChannelLayout:
        if (codec->header.channels < 1)
            return kAudioCodecStateError;
        size = nls_channel_layout_size(codec->header.channels);
        writable = !codec->initialized;
        break;
    case kAudioCodecPropertyPacketFrameSize:
    case kAudioCodecPropertyHasVariablePacketByteSizes:
    case kAudioCodecPropertyMaximumPacketByteSize:
    case kAudioCodecPropertyRequiresPacketDescription:
    case kAudioCodecPropertyEmploysDependentPackets:
    case kAudioCodecPropertyIsInitialized:
    case kAudioCodecPropertyMinimumNumberInputPackets:
    case kAudioCodecPropertyMinimumNumberOutputPackets:
    case kAudioCodecPropertyDoesSampleRateConversion:
        size = sizeof(UInt32);
        break;
    case kAudioCodecPropertyNameCFString:
    case kAudioCodecPropertyManufacturerCFString:
    case kAudioCodecPropertyFormatCFString:
        size = sizeof(CFStringRef);
        break;
    default:
        return kAudioCodecUnknownPropertyError;
    }
    if (out_size)
        *out_size = size;
    if (out_writable)
        *out_writable = writable;
    return noErr;
}

static OSStatus nls_put(const void *src, UInt32 src_size, UInt32 *io_size, void *dst)
{
    if (!io_size || !dst)
        return kAudio_ParamError;
    if (*io_size < src_size)
        return kAudioCodecBadPropertySizeError;
    memcpy(dst, src, src_size);
    *io_size = src_size;
    return noErr;
}

static OSStatus nls_put_u32(UInt32 value, UInt32 *io_size, void *dst)
{
    return nls_put(&value, sizeof value, io_size, dst);
}

static OSStatus nls_supported(int codec_side, UInt32 *io_size, void *dst)
{
    AudioStreamBasicDescription *out;
    UInt32 need = 8 * sizeof(AudioStreamBasicDescription);
    int i;
    if (!io_size || !dst)
        return kAudio_ParamError;
    if (*io_size < need)
        return kAudioCodecBadPropertySizeError;
    out = dst;
    for (i = 0; i < 8; i++)
        out[i] = nls_profile_asbd(codec_side, i + 1);
    *io_size = need;
    return noErr;
}

static OSStatus nls_get_property(void *self, AudioCodecPropertyID property,
                                 UInt32 *io_size, void *out_data)
{
    NLSInstance *codec = self;
    const uint32_t *tags = NULL;
    int count = 0;
    int i;
    if (!codec)
        return kAudio_ParamError;
    switch (property) {
    case kAudioCodecPropertySupportedInputFormats:
        return nls_supported(nls_payload_is_input(codec), io_size, out_data);
    case kAudioCodecPropertySupportedOutputFormats:
        return nls_supported(!nls_payload_is_input(codec), io_size, out_data);
    case kAudioCodecPropertyAvailableInputSampleRates:
    case kAudioCodecPropertyAvailableOutputSampleRates: {
        AudioValueRange range;
        range.mMinimum = NLS_RATE_MIN;
        range.mMaximum = NLS_RATE_MAX;
        return nls_put(&range, sizeof range, io_size, out_data);
    }
    case kAudioCodecPropertyAvailableNumberChannels: {
        UInt32 channels[8];
        if (!io_size || !out_data || *io_size < sizeof channels)
            return kAudioCodecBadPropertySizeError;
        for (i = 0; i < 8; i++)
            channels[i] = (UInt32)(i + 1);
        return nls_put(channels, sizeof channels, io_size, out_data);
    }
    case kAudioCodecPropertyAvailableInputChannelLayoutTags:
    case kAudioCodecPropertyAvailableOutputChannelLayoutTags: {
        AudioChannelLayoutTag out_tags[6];
        nls_stock_tags(&tags, &count);
        if (count != 6)
            return kAudioCodecUnspecifiedError;
        for (i = 0; i < 6; i++)
            out_tags[i] = tags[i];
        return nls_put(out_tags, sizeof out_tags, io_size, out_data);
    }
    case kAudioCodecPropertyCurrentInputFormat:
        if (!codec->has_input)
            return kAudioCodecStateError;
        return nls_put(&codec->input_format, sizeof codec->input_format, io_size, out_data);
    case kAudioCodecPropertyCurrentOutputFormat:
        if (!codec->has_output)
            return kAudioCodecStateError;
        return nls_put(&codec->output_format, sizeof codec->output_format, io_size, out_data);
    case kAudioCodecPropertyMagicCookie:
        if (!codec->has_cookie)
            return kAudioCodecStateError;
        return nls_put(codec->cookie, (UInt32)nls_header_span(codec->header.version),
                       io_size, out_data);
    case kAudioCodecPropertyCurrentInputSampleRate:
    case kAudioCodecPropertyCurrentOutputSampleRate: {
        Float64 rate = codec->header.sample_rate > 0.0f
            ? codec->header.sample_rate : (Float64)NLS_SAMPLE_RATE;
        return nls_put(&rate, sizeof rate, io_size, out_data);
    }
    case kAudioCodecPropertyCurrentInputChannelLayout:
    case kAudioCodecPropertyCurrentOutputChannelLayout:
        if (codec->header.channels < 1)
            return kAudioCodecStateError;
        if (nls_fill_channel_layout(codec->header.channels, out_data, io_size) != 0)
            return kAudioCodecBadPropertySizeError;
        return noErr;
    case kAudioCodecPropertyPacketFrameSize:
        return nls_put_u32(1, io_size, out_data);
    case kAudioCodecPropertyHasVariablePacketByteSizes:
    case kAudioCodecPropertyRequiresPacketDescription:
    case kAudioCodecPropertyEmploysDependentPackets:
    case kAudioCodecPropertyDoesSampleRateConversion:
        return nls_put_u32(0, io_size, out_data);
    case kAudioCodecPropertyMaximumPacketByteSize: {
        UInt32 bytes = codec->header.channels
            ? nls_codec_frame_bytes(&codec->header) : 8u * 4u;
        return nls_put_u32(bytes, io_size, out_data);
    }
    case kAudioCodecPropertyIsInitialized:
        return nls_put_u32(codec->initialized ? 1u : 0u, io_size, out_data);
    case kAudioCodecPropertyMinimumNumberInputPackets:
    case kAudioCodecPropertyMinimumNumberOutputPackets:
        return nls_put_u32(1, io_size, out_data);
    case kAudioCodecPropertyNameCFString:
    case kAudioCodecPropertyFormatCFString:
    case kAudioCodecPropertyManufacturerCFString: {
        const char *text = property == kAudioCodecPropertyManufacturerCFString
            ? "nonlineari" : "NLS Codec";
        CFStringRef string;
        if (!io_size || !out_data || *io_size < sizeof string)
            return kAudioCodecBadPropertySizeError;
        string = CFStringCreateWithCString(kCFAllocatorDefault, text, kCFStringEncodingUTF8);
        if (!string)
            return kAudio_MemFullError;
        memcpy(out_data, &string, sizeof string);
        *io_size = sizeof string;
        return noErr;
    }
    default:
        return kAudioCodecUnknownPropertyError;
    }
}

static OSStatus nls_adopt_rate(NLSInstance *self, Float64 rate)
{
    if (self->initialized)
        return kAudioCodecStateError;
    if (rate == 0.0)
        rate = self->header.sample_rate > 0.0f ? self->header.sample_rate : NLS_SAMPLE_RATE;
    if (!(rate >= NLS_RATE_MIN && rate <= NLS_RATE_MAX))
        return kAudioCodecUnsupportedFormatError;
    if (self->has_cookie && self->header.sample_rate != (float)rate)
        return kAudioCodecUnsupportedFormatError;
    if (!self->has_cookie)
        self->header.version = NLS_VERSION_FLOAT;
    self->header.sample_rate = (float)rate;
    if (self->header.class_id != NLS_CLASS_LOSSY &&
        self->header.class_id != NLS_CLASS_LOSSLESS)
        self->header.class_id = NLS_CLASS_NONLOSS;
    return noErr;
}

static OSStatus nls_set_cookie(NLSInstance *self, const void *data, UInt32 size)
{
    NLSHeader header;
    if (self->initialized)
        return kAudioCodecStateError;
    if (!data || nls_parse_header(data, size, &header) != 0)
        return kAudioCodecBadDataError;
    if (self->header.channels && self->header.channels != header.channels)
        return kAudioCodecUnsupportedFormatError;
    memset(self->cookie, 0, sizeof self->cookie);
    memcpy(self->cookie, data, (size_t)nls_header_span(header.version));
    self->has_cookie = 1;
    self->header = header;
    return noErr;
}

static OSStatus nls_set_property(void *self, AudioCodecPropertyID property,
                                 UInt32 size, const void *data)
{
    NLSInstance *codec = self;
    int channels = 0;
    if (!codec)
        return kAudio_ParamError;
    switch (property) {
    case kAudioCodecPropertyMagicCookie:
        return nls_set_cookie(codec, data, size);
    case kAudioCodecPropertyCurrentInputSampleRate:
    case kAudioCodecPropertyCurrentOutputSampleRate:
        if (size != sizeof(Float64) || !data)
            return kAudioCodecBadPropertySizeError;
        return nls_adopt_rate(codec, *(const Float64 *)data);
    case kAudioCodecPropertyCurrentInputChannelLayout:
    case kAudioCodecPropertyCurrentOutputChannelLayout:
        if (codec->initialized)
            return kAudioCodecStateError;
        if (nls_layout_profile_channels(data, &channels) != 0)
            return kAudioCodecUnsupportedFormatError;
        if (codec->header.channels && codec->header.channels != channels)
            return kAudioCodecUnsupportedFormatError;
        codec->header.channels = channels;
        return noErr;
    case kAudioCodecPropertyCurrentInputFormat:
    case kAudioCodecPropertyCurrentOutputFormat:
        if (codec->initialized)
            return kAudioCodecStateError;
        if (!data || size != sizeof(AudioStreamBasicDescription))
            return kAudioCodecBadPropertySizeError;
        {
            const AudioStreamBasicDescription *asbd = data;
            int is_input = property == kAudioCodecPropertyCurrentInputFormat;
            int want_codec = is_input ? nls_payload_is_input(codec) : !nls_payload_is_input(codec);
            if (asbd->mFormatID != 0 &&
                asbd->mFormatID != (want_codec ? (AudioFormatID)NLS_FORMAT_ID : kAudioFormatLinearPCM))
                return kAudioCodecUnsupportedFormatError;
            if (asbd->mChannelsPerFrame) {
                if (asbd->mChannelsPerFrame > 8)
                    return kAudioCodecUnsupportedFormatError;
                if (codec->header.channels &&
                    codec->header.channels != (int)asbd->mChannelsPerFrame)
                    return kAudioCodecUnsupportedFormatError;
                codec->header.channels = (int)asbd->mChannelsPerFrame;
            }
            if (nls_adopt_rate(codec, asbd->mSampleRate) != noErr)
                return kAudioCodecUnsupportedFormatError;
            if (is_input) {
                codec->input_format = *asbd;
                codec->has_input = 1;
            } else {
                codec->output_format = *asbd;
                codec->has_output = 1;
            }
        }
        return noErr;
    default:
        return kAudioCodecUnknownPropertyError;
    }
}

static OSStatus nls_initialize(void *self, const AudioStreamBasicDescription *in_format,
                               const AudioStreamBasicDescription *out_format,
                               const void *cookie, UInt32 cookie_size)
{
    NLSInstance *codec = self;
    OSStatus err;
    int frame;
    if (!codec)
        return kAudio_ParamError;
    if (cookie && cookie_size) {
        err = nls_set_cookie(codec, cookie, cookie_size);
        if (err)
            return err;
    }
    if (in_format) {
        err = nls_set_property(codec, kAudioCodecPropertyCurrentInputFormat,
                               sizeof *in_format, in_format);
        if (err)
            return err;
    }
    if (out_format) {
        err = nls_set_property(codec, kAudioCodecPropertyCurrentOutputFormat,
                               sizeof *out_format, out_format);
        if (err)
            return err;
    }
    if (codec->header.sample_rate == 0.0f)
        codec->header.sample_rate = (float)NLS_SAMPLE_RATE;
    if (codec->header.class_id != NLS_CLASS_LOSSY &&
        codec->header.class_id != NLS_CLASS_LOSSLESS)
        codec->header.class_id = NLS_CLASS_NONLOSS;
    if (!codec->has_cookie) {
        codec->header.version = NLS_VERSION_FLOAT;
        if (codec->header.class_id == NLS_CLASS_LOSSY && codec->header.quantum == 0.0f)
            codec->header.quantum = NLS_LOSSY_QUANTUM;
        if (codec->header.class_id == NLS_CLASS_LOSSLESS && codec->header.width == 0)
            codec->header.width = 4;
    }
    err = nls_use_header(codec, &codec->header);
    if (err)
        return err;
    frame = nls_payload_is_input(codec)
        ? (int)nls_codec_frame_bytes(&codec->header)
        : (int)nls_pcm_frame_bytes(&codec->header);
    if (codec->stream_ready)
        nls_stream_free(&codec->stream);
    if (nls_stream_init_frame(&codec->stream, frame) != 0)
        return kAudio_MemFullError;
    codec->stream_ready = 1;
    nls_coder_reset(&codec->coder);
    codec->initialized = 1;
    return noErr;
}

static OSStatus nls_uninitialize(void *self)
{
    NLSInstance *codec = self;
    if (!codec)
        return kAudio_ParamError;
    codec->initialized = 0;
    nls_stream_reset(&codec->stream);
    nls_coder_reset(&codec->coder);
    return noErr;
}

static OSStatus nls_append(void *self, const void *data, UInt32 *io_bytes,
                           UInt32 *io_packets, const AudioStreamPacketDescription *packets)
{
    NLSInstance *codec = self;
    size_t bytes, count;
    UInt32 frame;
    UInt32 i;
    if (!codec || !io_bytes)
        return kAudio_ParamError;
    if (!codec->initialized)
        return kAudioCodecStateError;
    bytes = *io_bytes;
    frame = (UInt32)codec->stream.frame_bytes;
    if (packets && io_packets && bytes > 0) {
        UInt32 expect = 0;
        for (i = 0; i < *io_packets; i++) {
            if (packets[i].mDataByteSize != frame ||
                packets[i].mStartOffset != (SInt64)expect)
                return kAudioCodecBadDataError;
            expect += frame;
        }
        if (expect > bytes)
            return kAudioCodecBadDataError;
    }
    count = io_packets ? *io_packets : 0;
    if (nls_stream_append(&codec->stream, data, &bytes, io_packets ? &count : NULL) == -2)
        return kAudio_MemFullError;
    if (bytes == 0 && *io_bytes != 0)
        return kAudioCodecBadDataError;
    *io_bytes = (UInt32)bytes;
    if (io_packets)
        *io_packets = (UInt32)count;
    return noErr;
}

static OSStatus nls_produce(void *self, void *out_data, UInt32 *io_bytes,
                            UInt32 *io_packets, AudioStreamPacketDescription *out_packets,
                            UInt32 *out_status)
{
    NLSInstance *codec = self;
    UInt32 in_frame, out_frame, want, produced;
    uint8_t frame[32];
    int32_t samples[NLS_MAX_CHANNELS];
    int status = NLS_PRODUCE_NEEDS_MORE;
    if (!codec || !io_bytes || !io_packets)
        return kAudio_ParamError;
    if (*io_packets > 0 && !out_data)
        return kAudio_ParamError;
    if (!codec->initialized)
        return kAudioCodecStateError;
    in_frame = (UInt32)codec->stream.frame_bytes;
    out_frame = nls_payload_is_input(codec)
        ? nls_pcm_frame_bytes(&codec->header)
        : nls_codec_frame_bytes(&codec->header);
    if (in_frame > sizeof frame || out_frame == 0 || codec->header.channels > NLS_MAX_CHANNELS)
        return kAudioCodecUnspecifiedError;
    want = *io_packets;
    produced = 0;
    while (produced < want) {
        size_t bytes = in_frame;
        size_t packets = 1;
        if ((produced + 1u) * out_frame > *io_bytes) {
            if (produced == 0 && codec->stream.size > 0) {
                if (out_status)
                    *out_status = kAudioCodecProduceOutputPacketFailure;
                return kAudioCodecNotEnoughBufferSpaceError;
            }
            status = NLS_PRODUCE_HAS_MORE;
            break;
        }
        if (nls_stream_produce(&codec->stream, frame, &bytes, &packets, &status) != 0)
            return kAudioCodecUnspecifiedError;
        if (packets == 0)
            break;
        if (codec->encoder) {
            nls_s24le_to_s32(frame, samples, (size_t)codec->header.channels);
            if (nls_coder_encode_frame(&codec->coder, samples,
                                       (uint8_t *)out_data + produced * out_frame) != 0)
                return kAudioCodecBadDataError;
        } else {
            if (nls_coder_decode_frame(&codec->coder, frame, samples) != 0)
                return kAudioCodecBadDataError;
            nls_s32_to_s24le(samples, (uint8_t *)out_data + produced * out_frame,
                             (size_t)codec->header.channels);
        }
        if (out_packets) {
            out_packets[produced].mStartOffset = (SInt64)produced * out_frame;
            out_packets[produced].mVariableFramesInPacket = 0;
            out_packets[produced].mDataByteSize = out_frame;
        }
        produced++;
    }
    if (produced > 0 && codec->stream.size > 0)
        status = NLS_PRODUCE_HAS_MORE;
    *io_bytes = produced * out_frame;
    *io_packets = produced;
    if (out_status)
        *out_status = (UInt32)status;
    return noErr;
}

static OSStatus nls_reset(void *self)
{
    NLSInstance *codec = self;
    if (!codec)
        return kAudio_ParamError;
    nls_stream_reset(&codec->stream);
    nls_coder_reset(&codec->coder);
    return noErr;
}

static AudioComponentMethod nls_lookup(SInt16 selector)
{
    switch (selector) {
    case kAudioCodecGetPropertyInfoSelect:
        return (AudioComponentMethod)nls_get_property_info;
    case kAudioCodecGetPropertySelect:
        return (AudioComponentMethod)nls_get_property;
    case kAudioCodecSetPropertySelect:
        return (AudioComponentMethod)nls_set_property;
    case kAudioCodecInitializeSelect:
        return (AudioComponentMethod)nls_initialize;
    case kAudioCodecUninitializeSelect:
        return (AudioComponentMethod)nls_uninitialize;
    case kAudioCodecAppendInputDataSelect:
        return (AudioComponentMethod)nls_append;
    case kAudioCodecProduceOutputDataSelect:
        return (AudioComponentMethod)nls_produce;
    case kAudioCodecResetSelect:
        return (AudioComponentMethod)nls_reset;
    default:
        return NULL;
    }
}

__attribute__((visibility("default")))
AudioComponentPlugInInterface *NLSCodecFactory(const AudioComponentDescription *desc)
{
    NLSInstance *codec;
    int encoder;
    int decoder;
    if (!desc)
        return NULL;
    if (desc->componentSubType != 0 && desc->componentSubType != NLS_FORMAT_ID)
        return NULL;
    if (desc->componentManufacturer != 0 && desc->componentManufacturer != NLS_MANUFACTURER)
        return NULL;
    encoder = desc->componentType == kAudioEncoderComponentType;
    decoder = desc->componentType == kAudioDecoderComponentType;
    if (!encoder && !decoder)
        return NULL;
    codec = calloc(1, sizeof *codec);
    if (!codec)
        return NULL;
    codec->interface.Open = nls_open;
    codec->interface.Close = nls_close;
    codec->interface.Lookup = nls_lookup;
    codec->interface.reserved = NULL;
    codec->encoder = encoder;
    codec->header.version = NLS_VERSION_FLOAT;
    codec->header.class_id = NLS_CLASS_NONLOSS;
    codec->header.sample_rate = (float)NLS_SAMPLE_RATE;
    return &codec->interface;
}

OSStatus NLSCodecRegister(void)
{
    AudioComponentDescription desc;
    CFStringRef name = CFSTR("NLS Codec");
    memset(&desc, 0, sizeof desc);
    desc.componentSubType = NLS_FORMAT_ID;
    desc.componentManufacturer = NLS_MANUFACTURER;
    desc.componentFlags = kAudioComponentFlag_SandboxSafe;
    desc.componentType = kAudioDecoderComponentType;
    if (!AudioComponentRegister(&desc, name, NLS_COMPONENT_VERSION, NLSCodecFactory))
        return kAudioCodecUnspecifiedError;
    desc.componentType = kAudioEncoderComponentType;
    if (!AudioComponentRegister(&desc, name, NLS_COMPONENT_VERSION, NLSCodecFactory))
        return kAudioCodecUnspecifiedError;
    return noErr;
}
