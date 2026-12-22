/*
 * XMB3DS - wave.h
 * Dedicated PS3 Dynamic Wave & Ribbon Rendering Engine:
 * - Multi-layered silky translucent ribbons with Gouraud alpha shading
 * - Multi-harmonic undulation & dynamic ribbon torsion (twist)
 * - Automatic seasonal background colors (12 PS3 calendar months)
 * - Circadian diurnal lighting adjustment (hour of the day)
 * - Configurable quality modes (High / Medium / Low / Off)
 */

#ifndef WAVE_H
#define WAVE_H

#include <3ds.h>
#include <citro2d.h>
#include <stdbool.h>

/* ── Wave Rendering Quality Modes ── */
typedef enum {
    WAVE_QUALITY_HIGH = 0,   /* 4 ribbons, 40 segments, dual-strip Gouraud */
    WAVE_QUALITY_MEDIUM,     /* 3 ribbons, 30 segments, dual-strip Gouraud */
    WAVE_QUALITY_LOW,        /* 2 ribbons, 20 segments, single-strip */
    WAVE_QUALITY_OFF,        /* Disabled: static background gradient (0 GPU cost) */
    WAVE_QUALITY_COUNT
} WaveQuality;

/* ── Theme & Color Modes ── */
typedef enum {
    THEME_AUTO_PS3 = 0,      /* Automatic: Month hue + Hour day/night brightness */
    THEME_BLUE_PS3,          /* Classic PS3 Navy Blue */
    THEME_PURPLE_PSP,        /* PSP Midnight Violet */
    THEME_RED,               /* Dynamic Crimson Red */
    THEME_BLACK,             /* Slate Onyx Black */
    THEME_COUNT
} XmbTheme;

/* ── Lifecycle & Updates ── */
void wave_init(void);
void wave_update(float dt);

/* ── Settings accessors ── */
void wave_setQuality(WaveQuality quality);
WaveQuality wave_getQuality(void);
const char *wave_getQualityName(WaveQuality quality);

void wave_setTheme(XmbTheme theme);
XmbTheme wave_getTheme(void);
const char *wave_getThemeName(XmbTheme theme);

/* ── Color queries ── */
u32 wave_getBgTopColor(void);
u32 wave_getBgBotColor(void);
u32 wave_getAccentColor(void);

/* ── Rendering ── */
void wave_renderBackground(float z);
int wave_renderRibbons(float z, float parallaxX);

#endif /* WAVE_H */

