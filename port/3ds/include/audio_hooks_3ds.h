#ifndef GTASA_3DS_AUDIO_HOOKS_H
#define GTASA_3DS_AUDIO_HOOKS_H

#include <dsound.h>

#include "audio_stats_3ds.h"

#ifdef __cplusplus
extern "C" {
#endif

// Reuse parked static DirectSound buffers and query their allocated PCM capacity.
bool PortAudioReuseStaticBuffer(IDirectSoundBuffer *buffer, LPCDSBUFFERDESC desc, int has3D);
DWORD PortAudioGetBufferCapacity(IDirectSoundBuffer *buffer);

#ifdef __cplusplus
}
#endif

#endif
