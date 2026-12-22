/*
 * XMB3DS - audio.c
 * Dedicated Audio Engine using libctru NDSP:
 * - Multi-channel mixing for authentic PS3 UI sound effects
 * - 16-bit PCM WAV playback from linearAlloc memory
 * - Hardware sound slider integration (HIDUSER_GetSoundVolume)
 * - Safe fallback if dspfirm.cdc is absent (never crashes)
 * - Theme override support from sdmc:/3ds/XMB3DS/theme/sounds/
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <3ds.h>
#include <3ds/allocator/linear.h>
#include "audio.h"

/* ═══════════════════════════════════════════════════════════════════════════
 *  Sound Definitions & Channels
 * ═══════════════════════════════════════════════════════════════════════════ */

typedef struct {
    void        *data;
    size_t       dataSize;
    u32          sampleRate;
    u16          channels;
    u16          format;
    ndspWaveBuf  waveBuf;
    bool         loaded;
} SoundEntry;

static const char *s_soundFilenames[SOUND_COUNT] = {
    "cursor.wav",
    "decide.wav",
    "cancel.wav",
    "error.wav",
    "boot.wav"
};

/* Channel mapping:
   Channel 0: Quick navigation cursor ticks
   Channel 1: Action confirmations / cancel / error
   Channel 2: Rich startup chime */
static const int s_soundChannels[SOUND_COUNT] = {
    0, /* SOUND_CURSOR */
    1, /* SOUND_DECIDE */
    1, /* SOUND_CANCEL */
    1, /* SOUND_ERROR  */
    2  /* SOUND_BOOT   */
};

static SoundEntry       s_sounds[SOUND_COUNT];
static bool             s_audioAvailable = false;
static AudioVolumeLevel s_volumeLevel    = AUDIO_VOL_100;

/* ═══════════════════════════════════════════════════════════════════════════
 *  WAV File Loader (Loads into linearAlloc memory)
 * ═══════════════════════════════════════════════════════════════════════════ */

static bool loadWavFile(const char *path, SoundEntry *entry)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    /* Read RIFF header */
    char riff[4];
    u32 fileSize;
    char wave[4];
    if (fread(riff, 1, 4, f) != 4 || memcmp(riff, "RIFF", 4) != 0 ||
        fread(&fileSize, 4, 1, f) != 1 ||
        fread(wave, 1, 4, f) != 4 || memcmp(wave, "WAVE", 4) != 0) {
        fclose(f);
        return false;
    }

    u16 audioFormat = 0;
    u16 numChannels = 0;
    u32 sampleRate = 0;
    u16 bitsPerSample = 0;
    u32 dataSize = 0;
    long dataOffset = 0;

    /* Scan RIFF chunks */
    char chunkId[4];
    u32 chunkSize = 0;
    while (fread(chunkId, 1, 4, f) == 4 && fread(&chunkSize, 4, 1, f) == 1) {
        if (memcmp(chunkId, "fmt ", 4) == 0) {
            long nextChunk = ftell(f) + chunkSize;
            u32 byteRate;
            u16 blockAlign;
            if (fread(&audioFormat, 2, 1, f) == 1 &&
                fread(&numChannels, 2, 1, f) == 1 &&
                fread(&sampleRate, 4, 1, f) == 1 &&
                fread(&byteRate, 4, 1, f) == 1 &&
                fread(&blockAlign, 2, 1, f) == 1 &&
                fread(&bitsPerSample, 2, 1, f) == 1) {
                /* Valid format chunk */
            }
            fseek(f, nextChunk, SEEK_SET);
        } else if (memcmp(chunkId, "data", 4) == 0) {
            dataSize = chunkSize;
            dataOffset = ftell(f);
            break;
        } else {
            /* Skip unknown chunk */
            fseek(f, chunkSize, SEEK_CUR);
        }
    }

    if (audioFormat != 1 || bitsPerSample != 16 || dataSize == 0 || dataOffset == 0) {
        fclose(f);
        return false;
    }

    /* Allocate buffer in 3DS linear memory for NDSP DSP access */
    void *linearBuf = linearAlloc(dataSize);
    if (!linearBuf) {
        fclose(f);
        return false;
    }

    fseek(f, dataOffset, SEEK_SET);
    if (fread(linearBuf, 1, dataSize, f) != dataSize) {
        linearFree(linearBuf);
        fclose(f);
        return false;
    }
    fclose(f);

    /* Flush cache so DSP sees the audio samples */
    DSP_FlushDataCache(linearBuf, dataSize);

    entry->data = linearBuf;
    entry->dataSize = dataSize;
    entry->sampleRate = sampleRate;
    entry->channels = numChannels;
    entry->format = (numChannels == 2) ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16;

    memset(&entry->waveBuf, 0, sizeof(ndspWaveBuf));
    entry->waveBuf.data_pcm16 = (s16 *)linearBuf;
    entry->waveBuf.nsamples = dataSize / (numChannels * sizeof(s16));
    entry->waveBuf.status = NDSP_WBUF_FREE;
    entry->waveBuf.looping = false;
    entry->loaded = true;

    return true;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Lifecycle
 * ═══════════════════════════════════════════════════════════════════════════ */

bool audio_init(void)
{
    memset(s_sounds, 0, sizeof(s_sounds));

    /* Initialize NDSP service (requires dspfirm.cdc) */
    Result res = ndspInit();
    if (R_FAILED(res)) {
        s_audioAvailable = false;
        return false;
    }

    s_audioAvailable = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);

    /* Configure channels */
    for (int ch = 0; ch < 3; ch++) {
        ndspChnReset(ch);
        ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
    }

    /* Load each sound effect:
       Priority 1: Custom theme on SD (sdmc:/3ds/XMB3DS/theme/sounds/<name>)
       Priority 2: Default embedded asset in RomFS (romfs:/sounds/<name>) */
    for (int i = 0; i < SOUND_COUNT; i++) {
        char sdPath[128];
        snprintf(sdPath, sizeof(sdPath), "sdmc:/3ds/XMB3DS/theme/sounds/%s", s_soundFilenames[i]);

        if (loadWavFile(sdPath, &s_sounds[i])) {
            continue;
        }

        char romfsPath[128];
        snprintf(romfsPath, sizeof(romfsPath), "romfs:/sounds/%s", s_soundFilenames[i]);
        loadWavFile(romfsPath, &s_sounds[i]);
    }

    return true;
}

void audio_free(void)
{
    if (s_audioAvailable) {
        for (int ch = 0; ch < 3; ch++) {
            ndspChnReset(ch);
        }
        ndspExit();
        s_audioAvailable = false;
    }

    for (int i = 0; i < SOUND_COUNT; i++) {
        if (s_sounds[i].data) {
            linearFree(s_sounds[i].data);
            s_sounds[i].data = NULL;
        }
        s_sounds[i].loaded = false;
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Sound Playback & Mixing
 * ═══════════════════════════════════════════════════════════════════════════ */

void audio_play(XmbSound sound)
{
    if (!s_audioAvailable || s_volumeLevel == AUDIO_VOL_MUTE)
        return;

    if (sound < 0 || sound >= SOUND_COUNT)
        return;

    SoundEntry *entry = &s_sounds[sound];
    if (!entry->loaded || !entry->data)
        return;

    /* Compute application volume factor */
    float appVol = 1.0f;
    switch (s_volumeLevel) {
        case AUDIO_VOL_100: appVol = 1.00f; break;
        case AUDIO_VOL_75:  appVol = 0.75f; break;
        case AUDIO_VOL_50:  appVol = 0.50f; break;
        case AUDIO_VOL_25:  appVol = 0.25f; break;
        case AUDIO_VOL_MUTE:return;
        default: break;
    }

    /* Hardware volume slider integration (HIDUSER_GetSoundVolume) */
    u8 hwVol = 63;
    if (R_SUCCEEDED(HIDUSER_GetSoundVolume(&hwVol))) {
        if (hwVol == 0) return; /* User physically pulled volume slider to zero */
        appVol *= ((float)hwVol / 63.0f);
    }

    int ch = s_soundChannels[sound];

    /* Reset channel to clear any currently finished buffer */
    ndspChnReset(ch);
    ndspChnSetFormat(ch, entry->format);
    ndspChnSetRate(ch, (float)entry->sampleRate);

    float mix[12];
    memset(mix, 0, sizeof(mix));
    mix[0] = appVol; /* Left */
    mix[1] = appVol; /* Right */
    ndspChnSetMix(ch, mix);

    /* Prepare wave buffer */
    entry->waveBuf.status = NDSP_WBUF_FREE;
    DSP_FlushDataCache(entry->data, entry->dataSize);

    ndspChnWaveBufAdd(ch, &entry->waveBuf);
}

void audio_setVolume(AudioVolumeLevel level)
{
    if (level < AUDIO_VOL_COUNT) {
        s_volumeLevel = level;
    }
}

AudioVolumeLevel audio_getVolume(void)
{
    return s_volumeLevel;
}

const char *audio_getVolumeName(AudioVolumeLevel level)
{
    switch (level) {
        case AUDIO_VOL_100: return "100 %";
        case AUDIO_VOL_75:  return "75 %";
        case AUDIO_VOL_50:  return "50 %";
        case AUDIO_VOL_25:  return "25 %";
        case AUDIO_VOL_MUTE:return "Muet";
        default:            return "100 %";
    }
}

bool audio_isAvailable(void)
{
    return s_audioAvailable;
}

float audio_getHardwareSliderVolume(void)
{
    u8 hwVol = 63;
    if (R_SUCCEEDED(HIDUSER_GetSoundVolume(&hwVol))) {
        return (float)hwVol / 63.0f;
    }
    return 1.0f;
}

