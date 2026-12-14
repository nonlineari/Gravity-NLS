/* Read and write one .nls catalog file as an AVAudioPCMBuffer.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT

   Speaker count stays 1..8. parseBit names one parse-bit channel
   from 1 through 2084, or 0 for none.
*/

#import <AVFoundation/AVFoundation.h>

NS_ASSUME_NONNULL_BEGIN

extern NSString * const NLSAudioErrorDomain;

typedef NS_ENUM(NSInteger, NLSAudioClass) {
    NLSAudioClassLossy = 0,
    NLSAudioClassLossless = 1,
    NLSAudioClassNonloss = 2,
};

@interface NLSAudioFile : NSObject

+ (nullable AVAudioPCMBuffer *)bufferWithContentsOfURL:(NSURL *)url
                                                 error:(NSError * _Nullable * _Nullable)error;

+ (BOOL)writeBuffer:(AVAudioPCMBuffer *)buffer
              toURL:(NSURL *)url
              class:(NLSAudioClass)audioClass
           parseBit:(unsigned)parseBit
            quantum:(float)quantum
              error:(NSError * _Nullable * _Nullable)error;

+ (AudioStreamBasicDescription)packedFormatWithChannels:(AVAudioChannelCount)channels
                                              sampleRate:(double)sampleRate;

@end

NS_ASSUME_NONNULL_END
