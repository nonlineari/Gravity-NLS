/* In-process registration of the NLS Codec AudioComponent.
   Copyright (c) 2026 nonlineari
   SPDX-License-Identifier: MIT

   The bundle factory is NLSCodecFactory. Subtype is NLSC.
   Manufacturer is nlsr. Types are adec and aenc.
*/

#ifndef NLS_COMPONENT_H
#define NLS_COMPONENT_H

#include <AudioToolbox/AudioToolbox.h>

#define NLS_FORMAT_ID          0x4E4C5343u /* 'NLSC' */
#define NLS_MANUFACTURER       0x6E6C7372u /* 'nlsr' */
#define NLS_COMPONENT_VERSION  0x00010000u

AudioComponentPlugInInterface *NLSCodecFactory(const AudioComponentDescription *desc);

/* Registers the decoder and the encoder in this process. */
OSStatus NLSCodecRegister(void);

#endif /* NLS_COMPONENT_H */
