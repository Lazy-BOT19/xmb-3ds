/*
 * XMB3DS - audio.h
 * Dedicated Audio Engine using libctru NDSP:
 * - Multi-channel mixing for authentic PS3 UI sound effects
 * - 16-bit PCM WAV playback from linearAlloc memory
 * - Hardware sound slider integration (HIDUSER_GetSoundVolume)
 * - Safe fallback if dspfirm.cdc is absent (never crashes)
 * - Theme override support from sdmc:/3ds/XMB3DS/theme/sounds/
 */

#ifndef AUDIO_H
#define AUDIO_H

#include <3ds.h>
#include <stdbool.h>

/* ── UI Sound Effects ── */
typedef enum {
    SOUND_CURSOR = 0,  /* Navigation tick / click */
    SOUND_DECIDE,      /* Confirm chime (A button) */
    SOUND_CANCEL,      /* Cancel / back chime (B button) */
    SOUND_ERROR,       /* Boundary / rejection buzzer */
    SOUND_BOOT,        /* Startup chime */
    SOUND_COUNT
} XmbSound;

/* ── Volume Levels ── */
typedef enum {
    AUDIO_VOL_100 = 0,
    AUDIO_VOL_75,
    AUDIO_VOL_50,
    AUDIO_VOL_25,
    AUDIO_VOL_MUTE,
    AUDIO_VOL_COUNT
} AudioVolumeLevel;

/* ── Lifecycle & Playback ── */
bool audio_init(void);
void audio_free(void);

void audio_play(XmbSound sound);

void audio_setVolume(AudioVolumeLevel level);
AudioVolumeLevel audio_getVolume(void);
const char *audio_getVolumeName(AudioVolumeLevel level);

bool audio_isAvailable(void);
float audio_getHardwareSliderVolume(void);

#endif /* AUDIO_H */

