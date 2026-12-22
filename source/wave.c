/*
 * XMB3DS - wave.c
 * Dedicated PS3 Dynamic Wave & Silky Ribbon Rendering Engine:
 * - 3 to 4 multi-layered translucent ribbons with dual-strip Gouraud alpha shading
 * - Multi-harmonic undulation & dynamic ribbon torsion (twist)
 * - Automatic seasonal background colors (12 PS3 calendar months)
 * - Circadian diurnal lighting adjustment (hour of the day)
 * - Configurable quality modes (High / Medium / Low / Off)
 */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <3ds.h>
#include <citro2d.h>
#include "wave.h"
#include "xmb_config.h"

/* ═══════════════════════════════════════════════════════════════════════════
 *  12 Authentic PS3 Monthly Colors (Extracted from Firmware Resources)
 * ═══════════════════════════════════════════════════════════════════════════ */

typedef struct {
    u8 r, g, b;
    const char *name;
} MonthColorDef;

static const MonthColorDef s_ps3MonthlyColors[12] = {
    { 182, 191, 199, "Janvier (Bleu Glace)" },
    { 204, 184,  27, "Fevrier (Or Pale)" },
    { 113, 170,  37, "Mars (Vert Printemps)" },
    { 220, 110, 128, "Avril (Rose Sakura)" },
    {  26, 123,  26, "Mai (Vert Emeraude)" },
    { 143, 111, 186, "Juin (Lavande)" },
    {  34, 184, 170, "Juillet (Cyan Turquoise)" },
    {   6,  54, 163, "Aout (Bleu Cobalt)" },
    { 120,  60, 150, "Septembre (Pourpre)" },
    { 194, 144,  15, "Octobre (Ocre Automne)" },
    { 140,  95,  60, "Novembre (Bronze Sepia)" },
    { 170,  30,  45, "Decembre (Rubis)" }
};

/* ═══════════════════════════════════════════════════════════════════════════
 *  Fixed Theme Presets
 * ═══════════════════════════════════════════════════════════════════════════ */

typedef struct {
    u32 bgTop, bgBot;
    u32 waveCore[4];
    u32 accent;
    const char *name;
} FixedThemeDef;

static const FixedThemeDef s_fixedThemes[THEME_COUNT] = {
    [THEME_AUTO_PS3] = {
        .name = "Automatique (PS3)"
    },
    [THEME_BLUE_PS3] = {
        .bgTop    = 0xFF3C1400, /* Dark navy ABGR */
        .bgBot    = 0xFF8B4513, /* Indigo tint */
        .waveCore = { 0x55FF9933, 0x48FFCC66, 0x3CFFEEAA, 0x24FFFFFF },
        .accent   = 0xFFFFBB55,
        .name     = "Bleu PS3"
    },
    [THEME_PURPLE_PSP] = {
        .bgTop    = 0xFF501430,
        .bgBot    = 0xFFA03070,
        .waveCore = { 0x55FF55CC, 0x48FF88DD, 0x3CFFAAEE, 0x24FFFFFF },
        .accent   = 0xFFFF88DD,
        .name     = "Violet PSP"
    },
    [THEME_RED] = {
        .bgTop    = 0xFF000828,
        .bgBot    = 0xFF1428A0,
        .waveCore = { 0x554466FF, 0x486688FF, 0x3C88AAFF, 0x24AACCFF },
        .accent   = 0xFF5588FF,
        .name     = "Rouge"
    },
    [THEME_BLACK] = {
        .bgTop    = 0xFF181212,
        .bgBot    = 0xFF322424,
        .waveCore = { 0x55555555, 0x48777777, 0x3C999999, 0x24BBBBBB },
        .accent   = 0xFFAAAAAA,
        .name     = "Noir"
    }
};

/* ═══════════════════════════════════════════════════════════════════════════
 *  State
 * ═══════════════════════════════════════════════════════════════════════════ */

static WaveQuality s_quality = WAVE_QUALITY_HIGH;
static XmbTheme    s_theme   = THEME_AUTO_PS3;

static float s_waveTime      = 0.0f;
static float s_colorTimer    = 10.0f; /* Trigger immediate update on first tick */

/* Dynamically resolved colors */
static u32 s_resolvedBgTop   = 0xFF3C1400;
static u32 s_resolvedBgBot   = 0xFF8B4513;
static u32 s_resolvedAccent  = 0xFFFFBB55;
static u32 s_resolvedWaves[4]= { 0x55FF9933, 0x48FFCC66, 0x3CFFEEAA, 0x24FFFFFF };

static char s_monthName[32]  = "Janvier";

/* ═══════════════════════════════════════════════════════════════════════════
 *  Helpers
 * ═══════════════════════════════════════════════════════════════════════════ */

static inline float lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

static inline u8 clampU8(float val)
{
    if (val < 0.0f)   return 0;
    if (val > 255.0f) return 255;
    return (u8)val;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Dynamic Color Computation (Month & Hour)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void updateDynamicColors(void)
{
    if (s_theme != THEME_AUTO_PS3) {
        /* Use fixed theme preset directly */
        const FixedThemeDef *def = &s_fixedThemes[s_theme];
        s_resolvedBgTop  = def->bgTop;
        s_resolvedBgBot  = def->bgBot;
        s_resolvedAccent = def->accent;
        for (int i = 0; i < 4; i++) {
            s_resolvedWaves[i] = def->waveCore[i];
        }
        return;
    }

    /* ── Read System Clock ── */
    time_t rawTime;
    time(&rawTime);
    struct tm *t = localtime(&rawTime);

    int m     = t->tm_mon;       /* 0..11 */
    int mNext = (m + 1) % 12;
    int day   = t->tm_mday;      /* 1..31 */
    snprintf(s_monthName, sizeof(s_monthName), "%s", s_ps3MonthlyColors[m].name);

    /* Smooth Inter-Month Interpolation across days */
    float dayProgress = (float)(day - 1) / 31.0f;
    if (dayProgress > 1.0f) dayProgress = 1.0f;

    float rBase = lerpf((float)s_ps3MonthlyColors[m].r, (float)s_ps3MonthlyColors[mNext].r, dayProgress);
    float gBase = lerpf((float)s_ps3MonthlyColors[m].g, (float)s_ps3MonthlyColors[mNext].g, dayProgress);
    float bBase = lerpf((float)s_ps3MonthlyColors[m].b, (float)s_ps3MonthlyColors[mNext].b, dayProgress);

    /* Circadian Diurnal Modulation (Hour of the day)
       Solar peak at 13h00 (brightest), nocturnal nadir at 01h00 (deepest dark) */
    float hourFloat = (float)t->tm_hour + (float)t->tm_min / 60.0f;
    float solarAngle = (hourFloat - 13.0f) * (2.0f * (float)M_PI / 24.0f);
    float solarFactor = (1.0f + cosf(solarAngle)) * 0.5f; /* 1.0 at 13h, 0.0 at 01h */

    float brightness = 0.28f + 0.72f * powf(solarFactor, 1.35f);

    /* Background Top (Deeper shade) & Bottom (More luminous tint) */
    u8 topR = clampU8(rBase * brightness * 0.32f);
    u8 topG = clampU8(gBase * brightness * 0.32f);
    u8 topB = clampU8(bBase * brightness * 0.32f);
    s_resolvedBgTop = C2D_Color32(topR, topG, topB, 0xFF);

    u8 botR = clampU8(rBase * brightness * 0.82f);
    u8 botG = clampU8(gBase * brightness * 0.82f);
    u8 botB = clampU8(bBase * brightness * 0.82f);
    s_resolvedBgBot = C2D_Color32(botR, botG, botB, 0xFF);

    /* UI Accent Color */
    u8 accR = clampU8(rBase * 1.30f + 35.0f);
    u8 accG = clampU8(gBase * 1.30f + 35.0f);
    u8 accB = clampU8(bBase * 1.30f + 35.0f);
    s_resolvedAccent = C2D_Color32(accR, accG, accB, 0xFF);

    /* 4 Volumetric Ribbon Layers with Progressive Lightness & Sheen */
    for (int w = 0; w < 4; w++) {
        float boost = 0.80f + (float)w * 0.22f;
        u8 wR = clampU8(rBase * boost + 20.0f);
        u8 wG = clampU8(gBase * boost + 20.0f);
        u8 wB = clampU8(bBase * boost + 20.0f);
        u8 alpha = (u8)(0x30 + w * 0x14);

        if (w == 3) {
            /* Topmost gossamer highlight ribbon (silky sheen) */
            s_resolvedWaves[w] = C2D_Color32(0xFF, 0xFF, 0xFF, 0x24);
        } else {
            s_resolvedWaves[w] = C2D_Color32(wR, wG, wB, alpha);
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Lifecycle & Updates
 * ═══════════════════════════════════════════════════════════════════════════ */

void wave_init(void)
{
    s_waveTime   = 0.0f;
    s_colorTimer = 10.0f;
    updateDynamicColors();
}

void wave_update(float dt)
{
    s_waveTime += dt * WAVE_SPEED_SCALE;

    /* Update dynamic color interpolation once per second */
    s_colorTimer += dt;
    if (s_colorTimer >= 1.0f) {
        s_colorTimer = 0.0f;
        updateDynamicColors();
    }
}

void wave_setQuality(WaveQuality quality)
{
    if (quality < WAVE_QUALITY_COUNT) {
        s_quality = quality;
    }
}

WaveQuality wave_getQuality(void)
{
    return s_quality;
}

const char *wave_getQualityName(WaveQuality quality)
{
    switch (quality) {
        case WAVE_QUALITY_HIGH:   return "Haute (4 rubans soyeux)";
        case WAVE_QUALITY_MEDIUM: return "Moyenne (3 rubans)";
        case WAVE_QUALITY_LOW:    return "Basse (2 rubans)";
        case WAVE_QUALITY_OFF:    return "Desactivee (Economique)";
        default:                  return "Inconnue";
    }
}

void wave_setTheme(XmbTheme theme)
{
    if (theme < THEME_COUNT) {
        s_theme = theme;
        updateDynamicColors();
    }
}

XmbTheme wave_getTheme(void)
{
    return s_theme;
}

const char *wave_getThemeName(XmbTheme theme)
{
    if (theme == THEME_AUTO_PS3) {
        return s_monthName;
    }
    return s_fixedThemes[theme].name;
}

u32 wave_getBgTopColor(void)
{
    return s_resolvedBgTop;
}

u32 wave_getBgBotColor(void)
{
    return s_resolvedBgBot;
}

u32 wave_getAccentColor(void)
{
    return s_resolvedAccent;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Rendering: Background Gradient
 * ═══════════════════════════════════════════════════════════════════════════ */

void wave_renderBackground(float z)
{
    C2D_DrawTriangle(0, 0, s_resolvedBgTop,
                     SCREEN_TOP_WIDTH, 0, s_resolvedBgTop,
                     0, SCREEN_TOP_HEIGHT, s_resolvedBgBot, z);
    C2D_DrawTriangle(SCREEN_TOP_WIDTH, 0, s_resolvedBgTop,
                     SCREEN_TOP_WIDTH, SCREEN_TOP_HEIGHT, s_resolvedBgBot,
                     0, SCREEN_TOP_HEIGHT, s_resolvedBgBot, z);
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Rendering: Silky Volumetric Ribbons (PICA200 Gouraud Shading)
 * ═══════════════════════════════════════════════════════════════════════════ */

int wave_renderRibbons(float z, float parallaxX)
{
    if (s_quality == WAVE_QUALITY_OFF)
        return 0;

    int ribbonCount = 4;
    int segments    = WAVE_SEGMENTS_HIGH;
    bool dualStrip  = true;

    if (s_quality == WAVE_QUALITY_MEDIUM) {
        ribbonCount = 3;
        segments    = WAVE_SEGMENTS_MED;
        dualStrip   = true;
    } else if (s_quality == WAVE_QUALITY_LOW) {
        ribbonCount = 2;
        segments    = WAVE_SEGMENTS_LOW;
        dualStrip   = false;
    }

    int trianglesDrawn = 0;
    float segW = SCREEN_TOP_WIDTH / (float)segments;

    for (int w = 0; w < ribbonCount; w++) {
        /* Multi-Harmonic Wave Parameters */
        float speed   = 0.52f + (float)w * 0.16f;
        float k1      = 0.014f + (float)w * 0.003f;
        float omega1  = speed * 0.85f;
        float phi1    = (float)w * 1.45f;
        float amp1    = (15.0f + (float)w * 6.0f) * (0.85f + 0.15f * sinf(s_waveTime * 0.25f + (float)w));

        float k2      = 0.025f - (float)w * 0.002f;
        float omega2  = speed * 1.20f;
        float phi2    = (float)w * 2.1f + 1.2f;
        float amp2    = 5.0f + (float)w * 2.0f;

        float k3      = 0.008f;
        float omega3  = speed * 0.40f;
        float phi3    = (float)w * 0.8f;
        float amp3    = 4.0f;

        /* Torsion / Ribbon Twist Parameters */
        float ktwist  = 0.018f + (float)w * 0.004f;
        float otwist  = speed * 0.60f;
        float baseH   = 14.0f + (float)w * 5.0f;
        float centerY = WAVE_BASE_Y + (float)w * 6.0f;

        /* Color Setup: Center Core (luminous) vs Edges (translucent zero alpha) */
        u32 clrCore = s_resolvedWaves[w];
        u32 clrEdge = clrCore & 0x00FFFFFF; /* Same RGB, Alpha = 0 for Gouraud falloff */

        for (int s = 0; s < segments; s++) {
            float x0 = (float)s * segW + parallaxX;
            float x1 = (float)(s + 1) * segW + parallaxX;

            /* Evaluate harmonic height at x0 and x1 */
            float y0_center = centerY + amp1 * sinf(x0 * k1 + s_waveTime * omega1 + phi1)
                                      + amp2 * sinf(x0 * k2 - s_waveTime * omega2 + phi2)
                                      + amp3 * cosf(x0 * k3 + s_waveTime * omega3 + phi3);
            float h0 = baseH * (0.55f + 0.45f * sinf(x0 * ktwist + s_waveTime * otwist + (float)w));
            float y0_top = y0_center - h0;
            float y0_bot = y0_center + h0;

            float y1_center = centerY + amp1 * sinf(x1 * k1 + s_waveTime * omega1 + phi1)
                                      + amp2 * sinf(x1 * k2 - s_waveTime * omega2 + phi2)
                                      + amp3 * cosf(x1 * k3 + s_waveTime * omega3 + phi3);
            float h1 = baseH * (0.55f + 0.45f * sinf(x1 * ktwist + s_waveTime * otwist + (float)w));
            float y1_top = y1_center - h1;
            float y1_bot = y1_center + h1;

            if (dualStrip) {
                /* ── Upper Strip: Edge (Alpha 0) -> Core (Alpha Max) ── */
                C2D_DrawTriangle(x0, y0_top, clrEdge,
                                 x1, y1_top, clrEdge,
                                 x0, y0_center, clrCore, z);
                C2D_DrawTriangle(x1, y1_top, clrEdge,
                                 x1, y1_center, clrCore,
                                 x0, y0_center, clrCore, z);

                /* ── Lower Strip: Core (Alpha Max) -> Edge (Alpha 0) ── */
                C2D_DrawTriangle(x0, y0_center, clrCore,
                                 x1, y1_center, clrCore,
                                 x0, y0_bot, clrEdge, z);
                C2D_DrawTriangle(x1, y1_center, clrCore,
                                 x1, y1_bot, clrEdge,
                                 x0, y0_bot, clrEdge, z);
                trianglesDrawn += 4;
            } else {
                /* Single Strip for Low Quality */
                C2D_DrawTriangle(x0, y0_top, clrEdge,
                                 x1, y1_top, clrEdge,
                                 x0, y0_bot, clrCore, z);
                C2D_DrawTriangle(x1, y1_top, clrEdge,
                                 x1, y1_bot, clrCore,
                                 x0, y0_bot, clrCore, z);
                trianglesDrawn += 2;
            }
        }
    }

    return trianglesDrawn;
}

