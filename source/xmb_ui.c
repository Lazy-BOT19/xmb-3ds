/*
 * XMB3DS - xmb_ui.c
 * Complete XMB UI with:
 * - GPU Tex3DS Spritesheet Icons (Categories, Sub-items, Theme overrides)
 * - NDSP Multi-channel Audio Engine (cursor, decide, cancel, error, boot chime)
 * - Title SMDH Icons with uniform rounded drop-shadow and clean border frames
 * - PS3 Dynamic Wave & Silky Ribbon rendering engine integration
 * - Automatic seasonal background colors & circadian day/night lighting
 * - Analog Circle Pad & D-Pad continuous scrolling with acceleration and inertia
 * - Safe START button behavior (toast on tap, emergency exit on 2.0s hold)
 * - Stereoscopic 3D parallax rendering (osGet3DSliderState / gfxSet3D)
 * - Commutable real-time Debug HUD overlay (SELECT button)
 * - Strict 2D culling for Old 3DS 60 FPS performance
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <3ds.h>
#include <3ds/allocator/linear.h>
#include <citro3d.h>
#include <citro2d.h>
#include "xmb_ui.h"
#include "titles.h"
#include "installer.h"
#include "apt_lifecycle.h"
#include "wave.h"
#include "audio.h"
#include "icons_sheet.h"
#include "options_menu.h"
#include "xmb_config.h"

/* ═══════════════════════════════════════════════════════════════════════════
 *  State
 * ═══════════════════════════════════════════════════════════════════════════ */

static int s_curCat = CAT_GAMES;
static int s_curItem[CAT_COUNT] = {0};

/* Floating-point continuous animated coordinates */
static float s_catAnimX   = (float)CAT_GAMES;
static float s_catTargetX = (float)CAT_GAMES;
static float s_itemAnimY[CAT_COUNT] = {0};
static float s_itemTargetY[CAT_COUNT] = {0};

/* Input Repeat & Continuous Scrolling State */
static int   s_lastItemDir = 0;
static float s_itemHoldTime = 0.0f;
static float s_itemRepeatTimer = 0.0f;
static float s_itemVelocity = 0.0f;
static float s_itemInertiaAccum = 0.0f;

static int   s_lastCatDir = 0;
static float s_catHoldTime = 0.0f;
static float s_catRepeatTimer = 0.0f;

/* Text Buffers (Cached static text vs dynamic per-frame text) */
static C2D_TextBuf s_staticTextBuf = NULL;
static C2D_TextBuf s_dynTextBuf    = NULL;

/* Spritesheet for authentic PS3 XMB icons */
static C2D_SpriteSheet s_iconsSheet = NULL;

/* Cached static text */
static C2D_Text s_txtCatNames[CAT_COUNT];
static C2D_Text s_txtSettings[SET_COUNT];
static C2D_Text s_txtBtnLaunch;
static C2D_Text s_txtBtnOptions;
static C2D_Text s_txtBtnFav;
static C2D_Text s_txtBtnDebug;
static C2D_Text s_txtEmptyList;

/* Throttled status queries (1 Hz) */
static float          s_statusTimer = 100.0f;
static float          s_animTime = 0.0f;
static char           s_timeStr[16] = "--:--";
static u8             s_battLevel = 5;
static bool           s_isCharging = false;
static AutobootStatus s_cachedAutoboot = AUTOBOOT_OFF;

/* Toast notification */
static char  s_toastMessage[128] = {0};
static float s_toastTimer        = 0.0f;

/* Debug HUD Overlay */
static bool  s_showDebugHud      = false;
static float s_fpsAverage        = 60.0f;
static float s_lastFrameTimeMs   = 16.6f;
static int   s_c2dDrawCalls      = 0;

/* Title launch request */
static bool         s_wantLaunch  = false;
static u64          s_launchTid   = 0;
static FS_MediaType s_launchMedia = MEDIATYPE_SD;

/* Exit request */
static bool s_wantQuit = false;

/* Labels */
static const char *s_rawCatNames[CAT_COUNT] = {
    "Parametres", "Cartouche", "Jeux 3DS", "Carte SD", "Favoris"
};
static const char *s_rawSettingsLabels[SET_COUNT] = {
    "Autoboot Luma3DS",
    "Interception touche HOME",
    "Theme et couleur",
    "Qualite de la vague",
    "Volume des effets sonores",
    "Luminosite de l'ecran",
    "Mode 3D stereoscopique",
    "Retour Menu Home",
    "Redemarrer la 3DS"
};

/* ═══════════════════════════════════════════════════════════════════════════
 *  Helpers
 * ═══════════════════════════════════════════════════════════════════════════ */

static inline float lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

static inline float clampf(float val, float minVal, float maxVal)
{
    if (val < minVal) return minVal;
    if (val > maxVal) return maxVal;
    return val;
}

static int getItemCount(int cat)
{
    switch (cat) {
        case CAT_SETTINGS:
            return SET_COUNT;
        case CAT_CARTRIDGE:
            return titles_getCartridge() ? 1 : 0;
        case CAT_GAMES:
            return titles_getCount();
        case CAT_SD:
            return sd_explorer_getCount();
        case CAT_FAVORITES:
            return favorites_getCount();
        default:
            return 0;
    }
}

static TitleEntry *getEntryForCatItem(int cat, int item)
{
    if (item < 0) return NULL;

    if (cat == CAT_CARTRIDGE) {
        if (item == 0) return titles_getCartridge();
        return NULL;
    }
    if (cat == CAT_GAMES) {
        if (item < titles_getCount()) return titles_getEntry(item);
        return NULL;
    }
    if (cat == CAT_FAVORITES) {
        int favIdx = 0;
        for (int i = 0; i < titles_getCount(); i++) {
            TitleEntry *e = titles_getEntry(i);
            if (e->isFavorite) {
                if (favIdx == item) return e;
                favIdx++;
            }
        }
        return NULL;
    }
    return NULL;
}

static void clampItem(int cat)
{
    int cnt = getItemCount(cat);
    if (cnt <= 0) {
        s_curItem[cat] = 0;
        s_itemTargetY[cat] = 0.0f;
    } else {
        if (s_curItem[cat] >= cnt) s_curItem[cat] = cnt - 1;
        if (s_curItem[cat] < 0)    s_curItem[cat] = 0;
        s_itemTargetY[cat] = (float)s_curItem[cat];
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Initialisation & Lifecycle
 * ═══════════════════════════════════════════════════════════════════════════ */

void xmb_init(void)
{
    wave_init();

    /* Initialize Audio Engine (NDSP) */
    if (!audio_init()) {
        /* Missing dspfirm.cdc or emulator without DSP LLE */
        xmb_showToast("Audio indisponible (dspfirm.cdc manquant)");
    } else {
        /* Play iconic warm PS3 boot chime */
        audio_play(SOUND_BOOT);
    }

    s_staticTextBuf = C2D_TextBufNew(TEXT_BUFFER_SIZE);
    s_dynTextBuf    = C2D_TextBufNew(TEXT_BUFFER_SIZE);

    /* Load GPU Spritesheet: Priority 1 = SD theme override, Priority 2 = RomFS default */
    s_iconsSheet = C2D_SpriteSheetLoad("sdmc:/3ds/XMB3DS/theme/gfx/icons.t3x");
    if (!s_iconsSheet) {
        s_iconsSheet = C2D_SpriteSheetLoad("romfs:/gfx/icons.t3x");
    }

    /* Cache static category texts */
    for (int c = 0; c < CAT_COUNT; c++) {
        C2D_TextParse(&s_txtCatNames[c], s_staticTextBuf, s_rawCatNames[c]);
        C2D_TextOptimize(&s_txtCatNames[c]);
    }

    /* Cache static settings labels */
    for (int s = 0; s < SET_COUNT; s++) {
        C2D_TextParse(&s_txtSettings[s], s_staticTextBuf, s_rawSettingsLabels[s]);
        C2D_TextOptimize(&s_txtSettings[s]);
    }

    /* Cache common button labels */
    C2D_TextParse(&s_txtBtnLaunch, s_staticTextBuf, "(A) Lancer");
    C2D_TextOptimize(&s_txtBtnLaunch);
    C2D_TextParse(&s_txtBtnOptions, s_staticTextBuf, "(X) Options");
    C2D_TextOptimize(&s_txtBtnOptions);
    C2D_TextParse(&s_txtBtnFav, s_staticTextBuf, "(Y) Favori");
    C2D_TextOptimize(&s_txtBtnFav);
    C2D_TextParse(&s_txtBtnDebug, s_staticTextBuf, "(SEL) Debug");
    C2D_TextOptimize(&s_txtBtnDebug);

    C2D_TextParse(&s_txtEmptyList, s_staticTextBuf, "(Aucun element)");
    C2D_TextOptimize(&s_txtEmptyList);

    /* Initial state */
    s_catAnimX   = (float)CAT_GAMES;
    s_catTargetX = (float)CAT_GAMES;
    for (int c = 0; c < CAT_COUNT; c++) {
        s_curItem[c] = 0;
        s_itemAnimY[c] = 0.0f;
        s_itemTargetY[c] = 0.0f;
    }

    s_cachedAutoboot = installer_getAutobootStatus();
    sd_explorer_init();
    favorites_init();
    options_menu_init();
}

void xmb_free(void)
{
    options_menu_free();
    sd_explorer_exit();
    favorites_exit();

    if (s_iconsSheet) {
        C2D_SpriteSheetFree(s_iconsSheet);
        s_iconsSheet = NULL;
    }

    audio_free();

    if (s_staticTextBuf) {
        C2D_TextBufDelete(s_staticTextBuf);
        s_staticTextBuf = NULL;
    }
    if (s_dynTextBuf) {
        C2D_TextBufDelete(s_dynTextBuf);
        s_dynTextBuf = NULL;
    }
}

void xmb_showToast(const char *message)
{
    if (!message) return;
    strncpy(s_toastMessage, message, sizeof(s_toastMessage) - 1);
    s_toastMessage[sizeof(s_toastMessage) - 1] = '\0';
    s_toastTimer = TOAST_DURATION;
}

void xmb_toggleDebugOverlay(void)
{
    s_showDebugHud = !s_showDebugHud;
    audio_play(SOUND_DECIDE);
    xmb_showToast(s_showDebugHud ? "Overlay Debug : ACTIVE" : "Overlay Debug : DESACTIVE");
}

bool xmb_isDebugOverlayVisible(void)
{
    return s_showDebugHud;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Input Handling: Continuous Scrolling with Circle Pad & D-Pad
 * ═══════════════════════════════════════════════════════════════════════════ */

void xmb_triggerItemActivation(int cat, int item)
{
    if (cat == CAT_SETTINGS) {
        audio_play(SOUND_DECIDE);
        switch (item) {
            case SET_AUTOBOOT_TOGGLE: {
                if (s_cachedAutoboot == AUTOBOOT_ON) {
                    installer_disableAutoboot();
                } else {
                    installer_enableAutoboot();
                }
                s_cachedAutoboot = installer_getAutobootStatus();
                xmb_showToast(installer_getLastMessage());
                break;
            }
            case SET_HOME_INTERCEPT: {
                bool current = apt_lifecycle_isHomeIntercepted();
                apt_lifecycle_setInterceptHome(!current);
                if (!current) {
                    xmb_showToast("Touche HOME interceptee par XMB");
                } else {
                    xmb_showToast("Touche HOME standard (Menu Nintendo)");
                }
                break;
            }
            case SET_THEME_CHANGE: {
                XmbTheme curTh = wave_getTheme();
                XmbTheme nextTh = (XmbTheme)((curTh + 1) % THEME_COUNT);
                wave_setTheme(nextTh);
                char buf[64];
                snprintf(buf, sizeof(buf), "Theme : %s", wave_getThemeName(nextTh));
                xmb_showToast(buf);
                break;
            }
            case SET_WAVE_QUALITY: {
                WaveQuality curQ = wave_getQuality();
                WaveQuality nextQ = (WaveQuality)((curQ + 1) % WAVE_QUALITY_COUNT);
                wave_setQuality(nextQ);
                char buf[64];
                snprintf(buf, sizeof(buf), "Qualite vague : %s", wave_getQualityName(nextQ));
                xmb_showToast(buf);
                break;
            }
            case SET_SOUND_VOLUME: {
                AudioVolumeLevel curVol = audio_getVolume();
                AudioVolumeLevel nextVol = (AudioVolumeLevel)((curVol + 1) % AUDIO_VOL_COUNT);
                audio_setVolume(nextVol);
                char buf[64];
                snprintf(buf, sizeof(buf), "Volume sonore : %s", audio_getVolumeName(nextVol));
                xmb_showToast(buf);
                break;
            }
            case SET_BRIGHTNESS: {
                quick_cycleBrightness();
                char buf[64];
                snprintf(buf, sizeof(buf), "Luminosite : %s", quick_getBrightnessName());
                xmb_showToast(buf);
                break;
            }
            case SET_3D_MODE: {
                quick_cycle3DMode();
                char buf[64];
                snprintf(buf, sizeof(buf), "Mode 3D : %s", quick_get3DModeName());
                xmb_showToast(buf);
                break;
            }
            case SET_GOTO_HOME_MENU:
                xmb_showToast("Retour Menu Home...");
                installer_launchHomeMenu();
                break;
            case SET_REBOOT:
                xmb_showToast("Redemarrage console...");
                installer_reboot();
                break;
        }
    } else if (cat == CAT_SD) {
        SdFileEntry *e = sd_explorer_getEntry(item);
        if (e) {
            if (e->type == SD_ENTRY_DIR) {
                audio_play(SOUND_DECIDE);
                if (strcmp(e->relName, "..") == 0) {
                    sd_explorer_up();
                } else {
                    sd_explorer_cd(e->fullPath);
                }
                s_curItem[CAT_SD] = 0;
                clampItem(CAT_SD);
            } else if (e->type == SD_ENTRY_3DSX) {
                audio_play(SOUND_DECIDE);
                Result rc = sd_launch3dsx(e->fullPath);
                if (R_SUCCEEDED(rc)) {
                    s_wantQuit = true;
                } else {
                    char buf[64];
                    snprintf(buf, sizeof(buf), "Erreur 3DSX (0x%08lX)", (unsigned long)rc);
                    xmb_showToast(buf);
                }
            } else if (e->type == SD_ENTRY_NDS) {
                audio_play(SOUND_DECIDE);
                Result rc = sd_launchNds(e->fullPath);
                if (R_FAILED(rc)) {
                    xmb_showToast("Aucun lanceur TWL detecte sur la console!");
                }
            }
        }
    } else if (cat == CAT_FAVORITES) {
        FavoriteItem *fav = favorites_get(item);
        if (fav) {
            audio_play(SOUND_DECIDE);
            if (fav->type == FAV_3DS_INSTALLED) {
                s_launchTid   = fav->titleId;
                s_launchMedia = fav->mediaType;
                s_wantLaunch  = true;
            } else if (fav->type == FAV_SD_3DSX) {
                Result rc = sd_launch3dsx(fav->path);
                if (R_SUCCEEDED(rc)) {
                    s_wantQuit = true;
                } else {
                    char buf[64];
                    snprintf(buf, sizeof(buf), "Erreur 3DSX (0x%08lX)", (unsigned long)rc);
                    xmb_showToast(buf);
                }
            } else if (fav->type == FAV_SD_NDS) {
                Result rc = sd_launchNds(fav->path);
                if (R_FAILED(rc)) {
                    xmb_showToast("Aucun lanceur TWL detecte sur la console!");
                }
            }
        }
    } else {
        /* Installed Title / Cartridge launch */
        TitleEntry *e = getEntryForCatItem(cat, item);
        if (e) {
            audio_play(SOUND_DECIDE);
            s_launchTid   = e->titleId;
            s_launchMedia = e->mediaType;
            s_wantLaunch  = true;
        }
    }
}

void xmb_handleInput(u32 kDown, u32 kHeld, touchPosition touch, circlePosition circlePos)
{
    /* ── Options Submenu ── */
    if (options_menu_isOpen()) {
        if (options_menu_handleInput(kDown, kHeld))
            return;
    }

    /* ── X button (Triangle PS3): Toggle Options Submenu ── */
    if (kDown & KEY_X) {
        options_menu_open(s_curCat, s_curItem[s_curCat]);
        audio_play(SOUND_DECIDE);
        return;
    }

    /* ── START button: Safe tap toast vs emergency hold ── */
    if (kDown & KEY_START) {
        audio_play(SOUND_CANCEL);
        xmb_showToast("Maintenir START (2s) pour quitter d'urgence");
    }

    /* ── B button: Cancel chime / Parent folder in SD ── */
    if (kDown & KEY_B) {
        if (s_curCat == CAT_SD) {
            if (sd_explorer_up()) {
                audio_play(SOUND_CANCEL);
                s_curItem[CAT_SD] = 0;
                clampItem(CAT_SD);
            } else {
                audio_play(SOUND_CANCEL);
            }
        } else {
            audio_play(SOUND_CANCEL);
        }
    }

    /* ── SELECT button: Toggle Debug HUD Overlay ── */
    if (kDown & KEY_SELECT) {
        xmb_toggleDebugOverlay();
    }

    /* ═══════════════════════════════════════════════════════════════════
     *  Horizontal Category Navigation (Left / Right)
     * ═══════════════════════════════════════════════════════════════════ */
    int catDir = 0;
    if ((kHeld & KEY_LEFT) || (circlePos.dx < -CIRCLE_PAD_DEADZONE)) {
        catDir = -1;
    } else if ((kHeld & KEY_RIGHT) || (circlePos.dx > CIRCLE_PAD_DEADZONE)) {
        catDir = +1;
    }

    if (catDir != 0) {
        if (catDir != s_lastCatDir) {
            /* Initial step on first press or direction reverse */
            int nextCat = s_curCat + catDir;
            if (nextCat >= 0 && nextCat < CAT_COUNT) {
                s_curCat = nextCat;
                s_catTargetX = (float)s_curCat;
                clampItem(s_curCat);
                audio_play(SOUND_CURSOR);
            } else {
                audio_play(SOUND_ERROR);
            }
            s_catHoldTime = 0.0f;
            s_catRepeatTimer = REPEAT_INITIAL_DELAY;
        }
    } else {
        s_catHoldTime = 0.0f;
        s_catRepeatTimer = 0.0f;
    }
    s_lastCatDir = catDir;

    /* ═══════════════════════════════════════════════════════════════════
     *  Vertical Item Navigation (Up / Down)
     * ═══════════════════════════════════════════════════════════════════ */
    int itemDir = 0;
    if ((kHeld & KEY_UP) || (circlePos.dy > CIRCLE_PAD_DEADZONE)) {
        itemDir = -1;
    } else if ((kHeld & KEY_DOWN) || (circlePos.dy < -CIRCLE_PAD_DEADZONE)) {
        itemDir = +1;
    }

    if (itemDir != 0) {
        if (itemDir != s_lastItemDir) {
            /* Initial step on first press or direction reverse */
            int count = getItemCount(s_curCat);
            if (count > 0) {
                int next = s_curItem[s_curCat] + itemDir;
                if (next >= 0 && next < count) {
                    s_curItem[s_curCat] = next;
                    s_itemTargetY[s_curCat] = (float)next;
                    audio_play(SOUND_CURSOR);
                } else {
                    audio_play(SOUND_ERROR);
                }
            }
            s_itemHoldTime = 0.0f;
            s_itemRepeatTimer = REPEAT_INITIAL_DELAY;
            s_itemVelocity = 0.0f;
            s_itemInertiaAccum = 0.0f;
        }
    } else {
        s_itemHoldTime = 0.0f;
        s_itemRepeatTimer = 0.0f;
    }
    s_lastItemDir = itemDir;

    /* ── A button: Activate / Launch ── */
    if (kDown & KEY_A) {
        xmb_triggerItemActivation(s_curCat, s_curItem[s_curCat]);
    }

    /* ── Y button: Toggle favourite ── */
    if (kDown & KEY_Y) {
        if (s_curCat == CAT_GAMES || s_curCat == CAT_CARTRIDGE) {
            TitleEntry *e = getEntryForCatItem(s_curCat, s_curItem[s_curCat]);
            if (e) {
                if (favorites_hasInstalled(e->titleId)) {
                    favorites_removeInstalled(e->titleId);
                    audio_play(SOUND_CANCEL);
                    xmb_showToast("Retire des favoris");
                } else {
                    favorites_addInstalled(e->titleId, e->mediaType, e->name, e->publisher);
                    audio_play(SOUND_DECIDE);
                    xmb_showToast("Ajoute aux favoris (*)");
                }
                clampItem(CAT_FAVORITES);
            }
        } else if (s_curCat == CAT_SD) {
            SdFileEntry *e = sd_explorer_getEntry(s_curItem[CAT_SD]);
            if (e && e->type != SD_ENTRY_DIR) {
                FavItemType ft = (e->type == SD_ENTRY_3DSX) ? FAV_SD_3DSX : FAV_SD_NDS;
                if (favorites_hasPath(e->fullPath)) {
                    favorites_removePath(e->fullPath);
                    audio_play(SOUND_CANCEL);
                    xmb_showToast("Retire des favoris");
                } else {
                    favorites_addSdFile(ft, e->fullPath, e->name, e->subname);
                    audio_play(SOUND_DECIDE);
                    xmb_showToast("Ajoute aux favoris (*)");
                }
                clampItem(CAT_FAVORITES);
            }
        } else if (s_curCat == CAT_FAVORITES) {
            int cur = s_curItem[CAT_FAVORITES];
            if (favorites_remove(cur)) {
                audio_play(SOUND_CANCEL);
                clampItem(CAT_FAVORITES);
                xmb_showToast("Retire des favoris");
            }
        }
    }

    /* ── Bottom touch screen buttons ── */
    if (kDown & KEY_TOUCH) {
        float btnY = 200;
        float btnH = 30;

        /* [A] Lancer */
        if (touch.px >= 10 && touch.px <= 80 && touch.py >= btnY && touch.py <= btnY + btnH) {
            xmb_triggerItemActivation(s_curCat, s_curItem[s_curCat]);
        }
        /* [X] Options */
        if (touch.px >= 86 && touch.px <= 158 && touch.py >= btnY && touch.py <= btnY + btnH) {
            options_menu_open(s_curCat, s_curItem[s_curCat]);
            audio_play(SOUND_DECIDE);
        }
        /* [Y] Favori */
        if (touch.px >= 164 && touch.px <= 234 && touch.py >= btnY && touch.py <= btnY + btnH) {
            TitleEntry *e = getEntryForCatItem(s_curCat, s_curItem[s_curCat]);
            if (e) {
                audio_play(SOUND_DECIDE);
                for (int i = 0; i < titles_getCount(); i++) {
                    if (titles_getEntry(i)->titleId == e->titleId) {
                        titles_toggleFavorite(i);
                        clampItem(CAT_FAVORITES);
                        xmb_showToast(e->isFavorite ? "Ajoute aux favoris (*)" : "Retire des favoris");
                        break;
                    }
                }
            }
        }
        /* [SEL] Debug */
        if (touch.px >= 240 && touch.px <= 310 && touch.py >= btnY && touch.py <= btnY + btnH) {
            xmb_toggleDebugOverlay();
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Per-frame Updates & Physics
 * ═══════════════════════════════════════════════════════════════════════════ */

void xmb_update(float dt)
{
    s_animTime += dt;
    s_lastFrameTimeMs = dt * 1000.0f;
    s_fpsAverage = lerpf(s_fpsAverage, (dt > 0.0f ? 1.0f / dt : 60.0f), 0.1f);

    /* ── Update Wave Engine ── */
    wave_update(dt);

    /* ── Update Options Menu ── */
    options_menu_update(dt);

    /* ── Continuous Horizontal Repeat ── */
    if (s_lastCatDir != 0) {
        s_catHoldTime += dt;
        s_catRepeatTimer -= dt;
        if (s_catRepeatTimer <= 0.0f) {
            int nextCat = s_curCat + s_lastCatDir;
            if (nextCat >= 0 && nextCat < CAT_COUNT) {
                s_curCat = nextCat;
                s_catTargetX = (float)s_curCat;
                clampItem(s_curCat);
                audio_play(SOUND_CURSOR);
            }
            float t = clampf(s_catHoldTime / REPEAT_ACCEL_DURATION, 0.0f, 1.0f);
            float interval = lerpf(REPEAT_INTERVAL_START, REPEAT_INTERVAL_MIN * 1.5f, t);
            s_catRepeatTimer = interval;
        }
    }

    /* ── Continuous Vertical Repeat & Acceleration ── */
    if (s_lastItemDir != 0) {
        s_itemHoldTime += dt;
        s_itemRepeatTimer -= dt;
        if (s_itemRepeatTimer <= 0.0f) {
            int count = getItemCount(s_curCat);
            if (count > 0) {
                int next = s_curItem[s_curCat] + s_lastItemDir;
                if (next >= 0 && next < count) {
                    s_curItem[s_curCat] = next;
                    s_itemTargetY[s_curCat] = (float)next;
                    audio_play(SOUND_CURSOR);
                }
            }
            float t = clampf(s_itemHoldTime / REPEAT_ACCEL_DURATION, 0.0f, 1.0f);
            float interval = lerpf(REPEAT_INTERVAL_START, REPEAT_INTERVAL_MIN, t);
            s_itemRepeatTimer = interval;
            s_itemVelocity = (float)s_lastItemDir * (1.0f / interval);
        }
    } else {
        /* Momentum / Inertia decay on release */
        if (fabsf(s_itemVelocity) > 4.0f) {
            s_itemVelocity *= expf(-INERTIA_DECAY_RATE * dt);
            s_itemInertiaAccum += s_itemVelocity * dt;
            if (fabsf(s_itemInertiaAccum) >= 1.0f) {
                int step = (s_itemInertiaAccum > 0.0f) ? 1 : -1;
                int count = getItemCount(s_curCat);
                if (count > 0) {
                    int next = s_curItem[s_curCat] + step;
                    if (next >= 0 && next < count) {
                        s_curItem[s_curCat] = next;
                        s_itemTargetY[s_curCat] = (float)next;
                        audio_play(SOUND_CURSOR);
                    }
                }
                s_itemInertiaAccum -= (float)step;
            }
        } else {
            s_itemVelocity = 0.0f;
            s_itemInertiaAccum = 0.0f;
        }
    }

    /* ── Exponential Smoothing & Spring Physics (Frame-rate independent) ── */
    s_catAnimX = s_catTargetX + (s_catAnimX - s_catTargetX) * expf(-ANIM_DECAY_RATE * dt);
    if (fabsf(s_catAnimX - s_catTargetX) < ANIM_SNAP_THRESHOLD) {
        s_catAnimX = s_catTargetX;
    }

    for (int c = 0; c < CAT_COUNT; c++) {
        s_itemAnimY[c] = s_itemTargetY[c] + (s_itemAnimY[c] - s_itemTargetY[c]) * expf(-ANIM_DECAY_RATE * dt);
        if (fabsf(s_itemAnimY[c] - s_itemTargetY[c]) < ANIM_SNAP_THRESHOLD) {
            s_itemAnimY[c] = s_itemTargetY[c];
        }
    }

    /* ── Check HOME button interception action ── */
    if (apt_lifecycle_checkHomeTriggered()) {
        s_curCat     = CAT_GAMES;
        s_catTargetX = (float)s_curCat;
        audio_play(SOUND_CANCEL);
        xmb_showToast("Action HOME XMB : retour aux jeux");
    }

    /* ── Throttled status queries (1 Hz) ── */
    s_statusTimer += dt;
    if (s_statusTimer >= STATUS_REFRESH_INTERVAL) {
        s_statusTimer = 0.0f;

        /* Time */
        time_t rawTime;
        time(&rawTime);
        struct tm *t = localtime(&rawTime);
        snprintf(s_timeStr, sizeof(s_timeStr), "%02d:%02d", t->tm_hour, t->tm_min);

        /* Battery & charging state */
        u8 battLevel = 5;
        if (R_SUCCEEDED(PTMU_GetBatteryLevel(&battLevel))) {
            s_battLevel = battLevel;
        }
        u8 chargeState = 0;
        if (R_SUCCEEDED(PTMU_GetBatteryChargeState(&chargeState))) {
            s_isCharging = (chargeState != 0);
        }

        /* Cached autoboot status */
        s_cachedAutoboot = installer_getAutobootStatus();
    }

    /* ── Toast timer ── */
    if (s_toastTimer > 0.0f) {
        s_toastTimer -= dt;
        if (s_toastTimer < 0.0f) s_toastTimer = 0.0f;
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Dynamic Text Helper (uses s_dynTextBuf)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void drawDynText(const char *str, float x, float y, float z,
                        float scaleX, float scaleY, u32 color, bool center)
{
    if (!str || str[0] == '\0') return;

    C2D_Text txt;
    C2D_TextParse(&txt, s_dynTextBuf, str);
    C2D_TextOptimize(&txt);

    if (center) {
        float tw = 0, th = 0;
        C2D_TextGetDimensions(&txt, scaleX, scaleY, &tw, &th);
        x -= tw * 0.5f;
    }

    C2D_DrawText(&txt, C2D_WithColor, x, y, z, scaleX, scaleY, color);
    s_c2dDrawCalls++;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Status Bar (Top Screen)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void drawStatusBar(float z, float parallaxX)
{
    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);

    /* Time */
    drawDynText(s_timeStr, SCREEN_TOP_WIDTH - 48 + parallaxX, 4, z, 0.44f, 0.44f, white, false);

    /* Graphical Battery Icon (Authentic PSP/PS3 style) */
    if (s_iconsSheet) {
        size_t battSprite = icons_sheet_battery_3_idx;
        if (s_isCharging) {
            /* Authentic PS3/PSP charging cycle (bars 1 -> 2 -> 3 -> bolt) */
            int chargeFrame = ((int)(s_animTime * 2.5f)) % 4;
            if (chargeFrame == 0) battSprite = icons_sheet_battery_1_idx;
            else if (chargeFrame == 1) battSprite = icons_sheet_battery_2_idx;
            else if (chargeFrame == 2) battSprite = icons_sheet_battery_3_idx;
            else battSprite = icons_sheet_battery_charge_idx;
        } else {
            if (s_battLevel <= 1) battSprite = icons_sheet_battery_0_idx;
            else if (s_battLevel == 2) battSprite = icons_sheet_battery_1_idx;
            else if (s_battLevel == 3 || s_battLevel == 4) battSprite = icons_sheet_battery_2_idx;
            else battSprite = icons_sheet_battery_3_idx;
        }
        C2D_Image battImg = C2D_SpriteSheetGetImage(s_iconsSheet, battSprite);
        float battX = SCREEN_TOP_WIDTH - 80.0f + parallaxX;
        float battY = 6.0f;
        C2D_DrawImageAt(battImg, battX, battY, z, NULL, 1.0f, 1.0f);
        s_c2dDrawCalls++;
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Category Icons (Horizontal Axis, PS3 Style Anchor)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void drawCategoryIcons(float z, float slider, float eyeSign)
{
    u32 accentColor = wave_getAccentColor();

    for (int c = 0; c < CAT_COUNT; c++) {
        float catDist = (float)c - s_catAnimX;
        float absDist = fabsf(catDist);

        /* Strict Culling */
        float px = CAT_ACTIVE_X + catDist * CAT_HORIZONTAL_SPACING;
        if (px + 40.0f < 0.0f || px - 40.0f > SCREEN_TOP_WIDTH)
            continue;

        float catFocus = clampf(1.0f - absDist, 0.0f, 1.0f);
        float catFocusSmooth = catFocus * catFocus * (3.0f - 2.0f * catFocus);

        float scale = lerpf(CAT_ICON_SCALE_INACTIVE, CAT_ICON_SCALE_ACTIVE, catFocusSmooth);
        float alpha = lerpf(0.38f, 1.0f, catFocusSmooth);

        /* Parallax depth: active category pops slightly forward */
        float catParallax = lerpf(PARALLAX_BASE, PARALLAX_ACTIVE_CAT, catFocusSmooth) * slider * eyeSign;
        float drawX = px + catParallax;

        /* Draw GPU Spritesheet Icon (or fallback) */
        if (s_iconsSheet) {
            size_t spriteIdx = 0;
            switch (c) {
                case CAT_SETTINGS:  spriteIdx = icons_sheet_cat_settings_idx; break;
                case CAT_CARTRIDGE: spriteIdx = icons_sheet_cat_cartridge_idx; break;
                case CAT_GAMES:     spriteIdx = icons_sheet_cat_games_idx; break;
                case CAT_SD:        spriteIdx = icons_sheet_cat_sd_idx; break;
                case CAT_FAVORITES: spriteIdx = icons_sheet_cat_favorites_idx; break;
            }
            C2D_Image img = C2D_SpriteSheetGetImage(s_iconsSheet, spriteIdx);
            C2D_ImageTint tint;
            C2D_AlphaImageTint(&tint, alpha);

            float iconW = (float)img.subtex->width * scale * 0.45f;
            C2D_DrawImageAt(img, drawX - iconW * 0.5f, CAT_Y_POS - 24, z, &tint, scale * 0.45f, scale * 0.45f);
            s_c2dDrawCalls++;
        }

        /* Category Label (only for active / near-active category with crossfade) */
        if (catFocusSmooth > 0.05f) {
            float lw = 0, lh = 0;
            C2D_TextGetDimensions(&s_txtCatNames[c], 0.52f, 0.52f, &lw, &lh);
            u32 nameColor = (accentColor & 0x00FFFFFF) | ((u32)(0xFF * catFocusSmooth) << 24);
            C2D_DrawText(&s_txtCatNames[c], C2D_WithColor, drawX - lw * 0.5f, CAT_Y_POS + 16, z, 0.52f, 0.52f, nameColor);
            s_c2dDrawCalls++;
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Item List: Continuous Distance Interpolation & Category Column Slide
 * ═══════════════════════════════════════════════════════════════════════════ */

static void drawItemList(float z, float slider, float eyeSign)
{
    u32 accentColor = wave_getAccentColor();

    /* Iterate through categories to support cross-column sliding and fading */
    for (int cat = 0; cat < CAT_COUNT; cat++) {
        float catDist = (float)cat - s_catAnimX;
        float absCatDist = fabsf(catDist);

        /* Cull columns completely outside viewport */
        if (absCatDist > 1.6f) continue;

        float colAlpha = clampf(1.0f - absCatDist * 1.35f, 0.0f, 1.0f);
        if (colAlpha <= 0.01f) continue;

        float colX = CAT_ACTIVE_X + catDist * CAT_HORIZONTAL_SPACING;
        int count  = getItemCount(cat);

        if (count == 0 && cat == s_curCat) {
            float tw = 0, th_dim = 0;
            C2D_TextGetDimensions(&s_txtEmptyList, 0.5f, 0.5f, &tw, &th_dim);
            u32 emptyClr = C2D_Color32(0x99, 0x99, 0x99, (u8)(0xFF * colAlpha));
            C2D_DrawText(&s_txtEmptyList, C2D_WithColor, colX - tw * 0.5f, ITEM_ANCHOR_Y + 16, z,
                         0.5f, 0.5f, emptyClr);
            s_c2dDrawCalls++;
            continue;
        }

        for (int i = 0; i < count; i++) {
            float dist = (float)i - s_itemAnimY[cat];
            float absDist = fabsf(dist);

            /* Breathing space / gap below focused item */
            float gap = (dist > 0.0f) ? (ITEM_GAP_BELOW * fminf(1.0f, dist)) : 0.0f;
            float py  = ITEM_ANCHOR_Y + dist * ITEM_SPACING_NORMAL + gap;

            /* Strict Culling */
            if (py + ITEM_ICON_BASE_SIZE < 0.0f || py - ITEM_ICON_BASE_SIZE > SCREEN_TOP_HEIGHT)
                continue;

            /* Continuous focus factor */
            float focus = clampf(1.0f - absDist, 0.0f, 1.0f);
            float focusSmooth = focus * focus * (3.0f - 2.0f * focus);

            float scale = lerpf(ITEM_SCALE_NORMAL, ITEM_SCALE_FOCUSED, focusSmooth);
            float itemAlpha = clampf(1.0f - absDist * 0.28f, 0.15f, 1.0f) * colAlpha;

            /* Upward fade-out: Prevent items from overlapping category horizontal axis */
            if (py < 92.0f) {
                float topFade = clampf((py - 68.0f) / 24.0f, 0.0f, 1.0f);
                itemAlpha *= topFade;
                if (topFade <= 0.001f)
                    continue;
            }

            u8 aByte = (u8)(itemAlpha * 255.0f);

            /* 3D Stereoscopic depth */
            float itemParallax = (cat == s_curCat ? lerpf(PARALLAX_BASE, PARALLAX_SELECTED_ITEM, focusSmooth) : PARALLAX_BASE) * slider * eyeSign;

            float iconSz = ITEM_ICON_BASE_SIZE * scale;
            float iconX  = colX - iconSz * 0.5f + itemParallax;
            float iconY  = py - iconSz * 0.5f;

            float textX  = colX + ITEM_LABEL_X_OFFSET + itemParallax;
            float textY  = py - 7.0f;

            /* Selected background highlight glow */
            if (focusSmooth > 0.1f) {
                u8 bgA = (u8)(0x20 * focusSmooth * colAlpha);
                C2D_DrawRectSolid(iconX - 6, iconY - 3, z - 0.01f,
                                  iconSz + SCREEN_TOP_WIDTH * 0.58f, iconSz + 6,
                                  C2D_Color32(0xFF, 0xFF, 0xFF, bgA));
                s_c2dDrawCalls++;
            }

            if (cat == CAT_SETTINGS) {
                /* ── Settings Category Item ── */
                if (s_iconsSheet) {
                    size_t spriteIdx = icons_sheet_item_home_idx;
                    switch (i) {
                        case SET_AUTOBOOT_TOGGLE: spriteIdx = icons_sheet_item_autoboot_idx; break;
                        case SET_HOME_INTERCEPT:  spriteIdx = icons_sheet_item_home_idx; break;
                        case SET_THEME_CHANGE:    spriteIdx = icons_sheet_item_theme_idx; break;
                        case SET_WAVE_QUALITY:    spriteIdx = icons_sheet_item_wave_idx; break;
                        case SET_SOUND_VOLUME:    spriteIdx = icons_sheet_item_theme_idx; break;
                        case SET_BRIGHTNESS:      spriteIdx = icons_sheet_item_theme_idx; break;
                        case SET_3D_MODE:         spriteIdx = icons_sheet_item_wave_idx; break;
                        case SET_GOTO_HOME_MENU:  spriteIdx = icons_sheet_item_homemenu_idx; break;
                        case SET_REBOOT:          spriteIdx = icons_sheet_item_reboot_idx; break;
                    }
                    C2D_Image img = C2D_SpriteSheetGetImage(s_iconsSheet, spriteIdx);
                    C2D_ImageTint tint;
                    C2D_AlphaImageTint(&tint, itemAlpha);
                    C2D_DrawImageAt(img, iconX, iconY, z, &tint, scale * 0.45f, scale * 0.45f);
                    s_c2dDrawCalls++;
                }

                u32 textColor = (focusSmooth > 0.5f) ? accentColor : C2D_Color32(0xCC, 0xCC, 0xCC, aByte);

                if (i == SET_AUTOBOOT_TOGGLE) {
                    char buf[128];
                    snprintf(buf, sizeof(buf), "%s [%s]", s_rawSettingsLabels[i],
                             s_cachedAutoboot == AUTOBOOT_ON ? "ACTIVE" : "DESACTIVE");
                    drawDynText(buf, textX, textY, z, 0.44f, 0.44f, textColor, false);
                } else if (i == SET_HOME_INTERCEPT) {
                    bool inter = apt_lifecycle_isHomeIntercepted();
                    char buf[128];
                    snprintf(buf, sizeof(buf), "%s [%s]", s_rawSettingsLabels[i],
                             inter ? "OUI (XMB)" : "NON (Menu Home)");
                    drawDynText(buf, textX, textY, z, 0.44f, 0.44f, textColor, false);
                } else if (i == SET_THEME_CHANGE) {
                    char buf[128];
                    snprintf(buf, sizeof(buf), "%s : %s", s_rawSettingsLabels[i], wave_getThemeName(wave_getTheme()));
                    drawDynText(buf, textX, textY, z, 0.44f, 0.44f, textColor, false);
                } else if (i == SET_WAVE_QUALITY) {
                    char buf[128];
                    snprintf(buf, sizeof(buf), "%s : %s", s_rawSettingsLabels[i], wave_getQualityName(wave_getQuality()));
                    drawDynText(buf, textX, textY, z, 0.44f, 0.44f, textColor, false);
                } else if (i == SET_SOUND_VOLUME) {
                    char buf[128];
                    snprintf(buf, sizeof(buf), "%s : %s", s_rawSettingsLabels[i], audio_getVolumeName(audio_getVolume()));
                    drawDynText(buf, textX, textY, z, 0.44f, 0.44f, textColor, false);
                } else if (i == SET_BRIGHTNESS) {
                    char buf[128];
                    snprintf(buf, sizeof(buf), "%s : %s", s_rawSettingsLabels[i], quick_getBrightnessName());
                    drawDynText(buf, textX, textY, z, 0.44f, 0.44f, textColor, false);
                } else if (i == SET_3D_MODE) {
                    char buf[128];
                    snprintf(buf, sizeof(buf), "%s : %s", s_rawSettingsLabels[i], quick_get3DModeName());
                    drawDynText(buf, textX, textY, z, 0.44f, 0.44f, textColor, false);
                } else {
                    C2D_DrawText(&s_txtSettings[i], C2D_WithColor, textX, textY, z, 0.44f, 0.44f, textColor);
                    s_c2dDrawCalls++;
                }
            } else if (cat == CAT_SD) {
                /* ── SD Card Explorer Item ── */
                SdFileEntry *e = sd_explorer_getEntry(i);
                if (!e) continue;

                /* Drop shadow */
                C2D_DrawRectSolid(iconX + 2.0f, iconY + 3.0f, z - 0.02f, iconSz, iconSz,
                                  C2D_Color32(0x00, 0x00, 0x00, (u8)(0x50 * itemAlpha)));
                s_c2dDrawCalls++;

                /* Icon rendering */
                if (e->type == SD_ENTRY_DIR && s_iconsSheet) {
                    C2D_Image img = C2D_SpriteSheetGetImage(s_iconsSheet, icons_sheet_item_folder_idx);
                    C2D_ImageTint tint;
                    C2D_AlphaImageTint(&tint, itemAlpha);
                    C2D_DrawImageAt(img, iconX, iconY, z, &tint, scale * 0.45f, scale * 0.45f);
                    s_c2dDrawCalls++;
                } else if (e->hasIcon) {
                    C2D_ImageTint tint;
                    C2D_AlphaImageTint(&tint, itemAlpha);
                    float s = scale;
                    if (e->iconSubTex && e->iconSubTex->width == 32) {
                        s *= (48.0f / 32.0f);
                    }
                    C2D_DrawImageAt(e->iconImage, iconX, iconY, z, &tint, s, s);
                    s_c2dDrawCalls++;
                } else if (s_iconsSheet) {
                    size_t sp = (e->type == SD_ENTRY_3DSX) ? icons_sheet_item_3dsx_idx : icons_sheet_item_nds_idx;
                    C2D_Image img = C2D_SpriteSheetGetImage(s_iconsSheet, sp);
                    C2D_ImageTint tint;
                    C2D_AlphaImageTint(&tint, itemAlpha);
                    C2D_DrawImageAt(img, iconX, iconY, z, &tint, scale * 0.45f, scale * 0.45f);
                    s_c2dDrawCalls++;
                }

                /* Border overlay */
                u32 borderClr = C2D_Color32(0xFF, 0xFF, 0xFF, (u8)(0x25 * itemAlpha));
                C2D_DrawRectSolid(iconX - 0.5f, iconY - 0.5f, z + 0.01f, iconSz + 1.0f, 1.0f, borderClr);
                C2D_DrawRectSolid(iconX - 0.5f, iconY + iconSz - 0.5f, z + 0.01f, iconSz + 1.0f, 1.0f, borderClr);
                C2D_DrawRectSolid(iconX - 0.5f, iconY, z + 0.01f, 1.0f, iconSz, borderClr);
                C2D_DrawRectSolid(iconX + iconSz - 0.5f, iconY, z + 0.01f, 1.0f, iconSz, borderClr);
                s_c2dDrawCalls += 4;

                /* Name and Subtitle */
                u32 titleColor = (focusSmooth > 0.5f) ? C2D_Color32(0xFF, 0xFF, 0xFF, aByte)
                                                      : C2D_Color32(0xAA, 0xAA, 0xAA, aByte);
                char shortName[56];
                strncpy(shortName, e->name, 48);
                shortName[48] = '\0';
                if (strlen(e->name) > 48) strcat(shortName, "...");
                drawDynText(shortName, textX, textY, z, 0.45f, 0.45f, titleColor, false);

                if (focusSmooth > 0.2f && e->subname[0] != '\0') {
                    u8 subA = (u8)(0xBB * focusSmooth * colAlpha);
                    u32 subClr = C2D_Color32(0x88, 0xAA, 0xDD, subA);
                    drawDynText(e->subname, textX, textY + ITEM_SUBTITLE_Y_OFFSET, z, 0.36f, 0.36f, subClr, false);
                }

                /* Favorite Indicator */
                if (favorites_hasPath(e->fullPath)) {
                    drawDynText("*", textX - 12, textY, z, 0.5f, 0.5f,
                                C2D_Color32(0xFF, 0xEE, 0x33, aByte), false);
                }
            } else if (cat == CAT_FAVORITES) {
                /* ── Unified Favorites Category Item ── */
                FavoriteItem *fav = favorites_get(i);
                if (!fav) continue;

                /* Drop shadow */
                C2D_DrawRectSolid(iconX + 2.0f, iconY + 3.0f, z - 0.02f, iconSz, iconSz,
                                  C2D_Color32(0x00, 0x00, 0x00, (u8)(0x50 * itemAlpha)));
                s_c2dDrawCalls++;

                /* Icon rendering */
                if (fav->hasIcon) {
                    C2D_ImageTint tint;
                    C2D_AlphaImageTint(&tint, itemAlpha);
                    float s = scale;
                    if (fav->iconSubTex && fav->iconSubTex->width == 32) {
                        s *= (48.0f / 32.0f);
                    }
                    C2D_DrawImageAt(fav->iconImage, iconX, iconY, z, &tint, s, s);
                    s_c2dDrawCalls++;
                } else if (s_iconsSheet) {
                    size_t sp = (fav->type == FAV_SD_3DSX) ? icons_sheet_item_3dsx_idx :
                                ((fav->type == FAV_SD_NDS) ? icons_sheet_item_nds_idx : icons_sheet_cat_games_idx);
                    C2D_Image img = C2D_SpriteSheetGetImage(s_iconsSheet, sp);
                    C2D_ImageTint tint;
                    C2D_AlphaImageTint(&tint, itemAlpha);
                    C2D_DrawImageAt(img, iconX, iconY, z, &tint, scale * 0.45f, scale * 0.45f);
                    s_c2dDrawCalls++;
                }

                /* Border overlay */
                u32 borderClr = C2D_Color32(0xFF, 0xFF, 0xFF, (u8)(0x25 * itemAlpha));
                C2D_DrawRectSolid(iconX - 0.5f, iconY - 0.5f, z + 0.01f, iconSz + 1.0f, 1.0f, borderClr);
                C2D_DrawRectSolid(iconX - 0.5f, iconY + iconSz - 0.5f, z + 0.01f, iconSz + 1.0f, 1.0f, borderClr);
                C2D_DrawRectSolid(iconX - 0.5f, iconY, z + 0.01f, 1.0f, iconSz, borderClr);
                C2D_DrawRectSolid(iconX + iconSz - 0.5f, iconY, z + 0.01f, 1.0f, iconSz, borderClr);
                s_c2dDrawCalls += 4;

                /* Name and Subtitle */
                u32 titleColor = (focusSmooth > 0.5f) ? C2D_Color32(0xFF, 0xFF, 0xFF, aByte)
                                                      : C2D_Color32(0xAA, 0xAA, 0xAA, aByte);
                char shortName[56];
                strncpy(shortName, fav->name, 48);
                shortName[48] = '\0';
                if (strlen(fav->name) > 48) strcat(shortName, "...");
                drawDynText(shortName, textX, textY, z, 0.45f, 0.45f, titleColor, false);

                if (focusSmooth > 0.2f && fav->subname[0] != '\0') {
                    u8 subA = (u8)(0xBB * focusSmooth * colAlpha);
                    u32 subClr = C2D_Color32(0x88, 0xAA, 0xDD, subA);
                    drawDynText(fav->subname, textX, textY + ITEM_SUBTITLE_Y_OFFSET, z, 0.36f, 0.36f, subClr, false);
                }

                /* Star badge */
                drawDynText("*", textX - 12, textY, z, 0.5f, 0.5f,
                            C2D_Color32(0xFF, 0xEE, 0x33, aByte), false);
            } else {
                /* ── Installed 3DS / Cartridge Entry ── */
                TitleEntry *e = getEntryForCatItem(cat, i);
                if (!e) continue;

                /* Soft Drop Shadow under title icon */
                C2D_DrawRectSolid(iconX + 2.0f, iconY + 3.0f, z - 0.02f, iconSz, iconSz,
                                  C2D_Color32(0x00, 0x00, 0x00, (u8)(0x50 * itemAlpha)));
                s_c2dDrawCalls++;

                /* Icon Rendering with Continuous Alpha Tinting */
                if (e->hasIcon) {
                    C2D_ImageTint tint;
                    C2D_AlphaImageTint(&tint, itemAlpha);
                    C2D_DrawImageAt(e->iconImage, iconX, iconY, z, &tint, scale, scale);
                    s_c2dDrawCalls++;
                } else {
                    /* Fallback styled rectangle */
                    u32 phClr = e->isDSiWare ? C2D_Color32(0x55, 0x33, 0x66, aByte)
                                             : C2D_Color32(0x33, 0x44, 0x66, aByte);
                    C2D_DrawRectSolid(iconX, iconY, z, iconSz, iconSz, phClr);
                    s_c2dDrawCalls++;
                }

                /* Uniform Crisp Border Overlay */
                u32 borderClr = C2D_Color32(0xFF, 0xFF, 0xFF, (u8)(0x25 * itemAlpha));
                C2D_DrawRectSolid(iconX - 0.5f, iconY - 0.5f, z + 0.01f, iconSz + 1.0f, 1.0f, borderClr);
                C2D_DrawRectSolid(iconX - 0.5f, iconY + iconSz - 0.5f, z + 0.01f, iconSz + 1.0f, 1.0f, borderClr);
                C2D_DrawRectSolid(iconX - 0.5f, iconY, z + 0.01f, 1.0f, iconSz, borderClr);
                C2D_DrawRectSolid(iconX + iconSz - 0.5f, iconY, z + 0.01f, 1.0f, iconSz, borderClr);
                s_c2dDrawCalls += 4;

                /* Title Name (interpolated brightness) */
                u32 titleColor = (focusSmooth > 0.5f) ? C2D_Color32(0xFF, 0xFF, 0xFF, aByte)
                                                      : C2D_Color32(0xAA, 0xAA, 0xAA, aByte);

                char shortName[56];
                strncpy(shortName, e->name, 48);
                shortName[48] = '\0';
                if (strlen(e->name) > 48) strcat(shortName, "...");

                drawDynText(shortName, textX, textY, z, 0.45f, 0.45f, titleColor, false);

                /* Subtitle / Publisher (visible under focused item) */
                if (focusSmooth > 0.2f && e->publisher[0] != '\0') {
                    u8 subA = (u8)(0xBB * focusSmooth * colAlpha);
                    u32 subClr = C2D_Color32(0x88, 0xAA, 0xDD, subA);
                    drawDynText(e->publisher, textX, textY + ITEM_SUBTITLE_Y_OFFSET, z, 0.36f, 0.36f, subClr, false);
                }

                /* Favorite Indicator */
                if (favorites_hasInstalled(e->titleId)) {
                    drawDynText("*", textX - 12, textY, z, 0.5f, 0.5f,
                                C2D_Color32(0xFF, 0xEE, 0x33, aByte), false);
                }
            }
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Debug HUD Overlay (Toggled via SELECT button)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void drawDebugOverlay(float z)
{
    if (!s_showDebugHud) return;

    float hudW = 176.0f;
    float hudH = 108.0f;
    float hudX = 8.0f;
    float hudY = 16.0f;

    C2D_DrawRectSolid(hudX, hudY, z, hudW, hudH, C2D_Color32(0x05, 0x0A, 0x14, 0xDF));
    C2D_DrawRectSolid(hudX, hudY, z + 0.01f, hudW, 1.5f, C2D_Color32(0x00, 0xEE, 0xFF, 0xFF));
    s_c2dDrawCalls += 2;

    char buf[64];
    float curY = hudY + 4.0f;

    snprintf(buf, sizeof(buf), "FPS: %.1f (%.1f ms)", s_fpsAverage, s_lastFrameTimeMs);
    drawDynText(buf, hudX + 6.0f, curY, z + 0.02f, 0.36f, 0.36f, C2D_Color32(0x00, 0xFF, 0xCC, 0xFF), false);
    curY += 14.0f;

    u32 linearFreeKB = linearSpaceFree() / 1024;
    snprintf(buf, sizeof(buf), "Linear Free: %lu KB", (unsigned long)linearFreeKB);
    drawDynText(buf, hudX + 6.0f, curY, z + 0.02f, 0.36f, 0.36f, C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), false);
    curY += 14.0f;

    float slider = osGet3DSliderState();
    snprintf(buf, sizeof(buf), "3D Slider: %d %%", (int)(slider * 100.0f));
    drawDynText(buf, hudX + 6.0f, curY, z + 0.02f, 0.36f, 0.36f, C2D_Color32(0xFF, 0xDD, 0x66, 0xFF), false);
    curY += 14.0f;

    snprintf(buf, sizeof(buf), "Audio (NDSP): %s", audio_isAvailable() ? "ACTIF" : "OFF");
    u32 audioClr = audio_isAvailable() ? C2D_Color32(0x55, 0xFF, 0x55, 0xFF) : C2D_Color32(0xFF, 0x66, 0x66, 0xFF);
    drawDynText(buf, hudX + 6.0f, curY, z + 0.02f, 0.35f, 0.35f, audioClr, false);
    curY += 14.0f;

    snprintf(buf, sizeof(buf), "Vague : %s", wave_getQualityName(wave_getQuality()));
    drawDynText(buf, hudX + 6.0f, curY, z + 0.02f, 0.33f, 0.33f, C2D_Color32(0x88, 0xDD, 0xFF, 0xFF), false);
    curY += 14.0f;

    snprintf(buf, sizeof(buf), "Draw Calls: ~%d", s_c2dDrawCalls);
    drawDynText(buf, hudX + 6.0f, curY, z + 0.02f, 0.35f, 0.35f, C2D_Color32(0xAA, 0xBB, 0xCC, 0xFF), false);
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Emergency Exit & Toast Overlays (Top Screen)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void drawEmergencyExitOverlay(float z, float parallaxX)
{
    float prog = apt_lifecycle_getEmergencyExitProgress();
    if (prog <= 0.0f) return;

    float barW = 260.0f;
    float barH = 26.0f;
    float barX = (SCREEN_TOP_WIDTH - barW) * 0.5f + parallaxX;
    float barY = 20.0f;

    C2D_DrawRectSolid(barX - 2, barY - 2, z, barW + 4, barH + 4, C2D_Color32(0xD0, 0x20, 0x20, 0xEE));
    C2D_DrawRectSolid(barX, barY, z + 0.01f, barW, barH, C2D_Color32(0x20, 0x10, 0x10, 0xFF));
    C2D_DrawRectSolid(barX, barY, z + 0.02f, barW * prog, barH, C2D_Color32(0xFF, 0x33, 0x33, 0xFF));
    s_c2dDrawCalls += 3;

    char buf[64];
    snprintf(buf, sizeof(buf), "SORTIE DE SECOURS (START) : %d %%", (int)(prog * 100.0f));
    drawDynText(buf, SCREEN_TOP_WIDTH * 0.5f + parallaxX, barY + 6.0f, z + 0.03f, 0.42f, 0.42f,
                C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), true);
}

static void drawToast(float z, float parallaxX)
{
    if (s_toastTimer <= 0.0f || s_toastMessage[0] == '\0')
        return;

    float alphaNorm = 1.0f;
    if (s_toastTimer < TOAST_FADE_DURATION) {
        alphaNorm = s_toastTimer / TOAST_FADE_DURATION;
    }
    u8 bgAlpha   = (u8)(0xDD * alphaNorm);
    u8 textAlpha = (u8)(0xFF * alphaNorm);

    u32 bgClr   = C2D_Color32(0x10, 0x14, 0x22, bgAlpha);
    u32 border  = C2D_Color32(0xEE, 0xBB, 0x44, bgAlpha);
    u32 textClr = C2D_Color32(0xFF, 0xFF, 0xFF, textAlpha);

    C2D_Text txt;
    C2D_TextParse(&txt, s_dynTextBuf, s_toastMessage);
    C2D_TextOptimize(&txt);
    float tw = 0, th_val = 0;
    C2D_TextGetDimensions(&txt, 0.44f, 0.44f, &tw, &th_val);

    float pillW = tw + 28.0f;
    float pillH = 24.0f;
    float pillX = (SCREEN_TOP_WIDTH - pillW) * 0.5f + parallaxX;
    float pillY = SCREEN_TOP_HEIGHT - pillH - 10.0f;

    C2D_DrawRectSolid(pillX, pillY, z, pillW, pillH, bgClr);
    C2D_DrawRectSolid(pillX, pillY, z + 0.01f, pillW, 1.5f, border);
    C2D_DrawText(&txt, C2D_WithColor, pillX + 14.0f, pillY + 4.0f, z + 0.02f, 0.44f, 0.44f, textClr);
    s_c2dDrawCalls += 3;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Bottom Screen: Detail panel & Touch controls
 * ═══════════════════════════════════════════════════════════════════════════ */

static void drawBottomPanel(float z)
{
    u32 bgClr       = C2D_Color32(0x14, 0x16, 0x24, 0xFF);
    u32 white       = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 gray        = C2D_Color32(0xAA, 0xAA, 0xAA, 0xFF);
    u32 warning     = C2D_Color32(0xFF, 0x88, 0x55, 0xFF);
    u32 accentColor = wave_getAccentColor();

    /* Background quad */
    C2D_DrawRectSolid(0, 0, z, SCREEN_BOT_WIDTH, SCREEN_BOT_HEIGHT, bgClr);
    C2D_DrawRectSolid(0, 0, z + 0.01f, SCREEN_BOT_WIDTH, 2, accentColor);
    s_c2dDrawCalls += 2;

    /* Category banner */
    float catW = 0, catH = 0;
    C2D_TextGetDimensions(&s_txtCatNames[s_curCat], 0.55f, 0.55f, &catW, &catH);
    C2D_DrawText(&s_txtCatNames[s_curCat], C2D_WithColor,
                 (SCREEN_BOT_WIDTH - catW) * 0.5f, 6, z + 0.02f, 0.55f, 0.55f, accentColor);
    s_c2dDrawCalls++;

    int cat  = s_curCat;
    int item = s_curItem[cat];

    if (cat == CAT_SETTINGS) {
        if (item >= 0 && item < SET_COUNT) {
            float lw = 0, lh = 0;
            C2D_TextGetDimensions(&s_txtSettings[item], 0.48f, 0.48f, &lw, &lh);
            C2D_DrawText(&s_txtSettings[item], C2D_WithColor,
                         (SCREEN_BOT_WIDTH - lw) * 0.5f, 32, z + 0.02f, 0.48f, 0.48f, white);
            s_c2dDrawCalls++;

            switch (item) {
                case SET_AUTOBOOT_TOGGLE: {
                    char buf[128];
                    snprintf(buf, sizeof(buf), "Etat actuel : %s",
                             s_cachedAutoboot == AUTOBOOT_ON ? "ACTIVE" : "DESACTIVE");
                    drawDynText(buf, SCREEN_BOT_WIDTH * 0.5f, 54, z + 0.02f, 0.44f, 0.44f, gray, true);

                    drawDynText("ATTENTION (Experimental) : En autoboot Luma,",
                                SCREEN_BOT_WIDTH * 0.5f, 74, z + 0.02f, 0.36f, 0.36f, warning, true);
                    drawDynText("le Home Menu officiel n'est pas encore charge.",
                                SCREEN_BOT_WIDTH * 0.5f, 88, z + 0.02f, 0.36f, 0.36f, warning, true);
                    drawDynText("HOME en jeu ou appui court Power peuvent geler.",
                                SCREEN_BOT_WIDTH * 0.5f, 102, z + 0.02f, 0.36f, 0.36f, warning, true);
                    drawDynText("Alternative stable : installer le CIA XMB3DS.",
                                SCREEN_BOT_WIDTH * 0.5f, 120, z + 0.02f, 0.38f, 0.38f, accentColor, true);
                    break;
                }
                case SET_HOME_INTERCEPT: {
                    bool inter = apt_lifecycle_isHomeIntercepted();
                    char buf[128];
                    snprintf(buf, sizeof(buf), "Statut : %s",
                             inter ? "Intercepte par XMB" : "Standard (Horizon OS)");
                    drawDynText(buf, SCREEN_BOT_WIDTH * 0.5f, 54, z + 0.02f, 0.44f, 0.44f, gray, true);
                    drawDynText("Si actif, la touche HOME execute une action XMB",
                                SCREEN_BOT_WIDTH * 0.5f, 76, z + 0.02f, 0.38f, 0.38f, white, true);
                    drawDynText("au lieu d'ouvrir le menu Nintendo.",
                                SCREEN_BOT_WIDTH * 0.5f, 92, z + 0.02f, 0.38f, 0.38f, white, true);
                    drawDynText("Securite : maintenez START 2s pour forcer la sortie.",
                                SCREEN_BOT_WIDTH * 0.5f, 114, z + 0.02f, 0.36f, 0.36f, accentColor, true);
                    break;
                }
                case SET_THEME_CHANGE:
                    drawDynText("Appuyez sur A pour changer de theme", SCREEN_BOT_WIDTH * 0.5f, 58, z + 0.02f, 0.42f, 0.42f, gray, true);
                    drawDynText("Auto (PS3) adapte la teinte selon le mois", SCREEN_BOT_WIDTH * 0.5f, 78, z + 0.02f, 0.38f, 0.38f, white, true);
                    drawDynText("et assombrit le fond la nuit automatiquement.", SCREEN_BOT_WIDTH * 0.5f, 94, z + 0.02f, 0.38f, 0.38f, white, true);
                    drawDynText("Modes fixes : Bleu PS3, Violet PSP, Rouge, Noir.", SCREEN_BOT_WIDTH * 0.5f, 114, z + 0.02f, 0.36f, 0.36f, accentColor, true);
                    break;
                case SET_WAVE_QUALITY:
                    drawDynText("Appuyez sur A pour regler la qualite des rubans", SCREEN_BOT_WIDTH * 0.5f, 58, z + 0.02f, 0.40f, 0.40f, gray, true);
                    drawDynText("Haute : 4 rubans soyeux avec ombre et surbrillance", SCREEN_BOT_WIDTH * 0.5f, 78, z + 0.02f, 0.37f, 0.37f, white, true);
                    drawDynText("Moyenne : 3 rubans | Basse : 2 rubans legers", SCREEN_BOT_WIDTH * 0.5f, 94, z + 0.02f, 0.37f, 0.37f, white, true);
                    drawDynText("Desactivee : economie maximale de batterie.", SCREEN_BOT_WIDTH * 0.5f, 114, z + 0.02f, 0.36f, 0.36f, accentColor, true);
                    break;
                case SET_SOUND_VOLUME: {
                    drawDynText("Appuyez sur A pour regler le volume des sons", SCREEN_BOT_WIDTH * 0.5f, 58, z + 0.02f, 0.40f, 0.40f, gray, true);
                    char buf[64];
                    snprintf(buf, sizeof(buf), "Niveau : %s", audio_getVolumeName(audio_getVolume()));
                    drawDynText(buf, SCREEN_BOT_WIDTH * 0.5f, 78, z + 0.02f, 0.42f, 0.42f, accentColor, true);
                    drawDynText("Respecte egalement le curseur de volume physique 3DS.", SCREEN_BOT_WIDTH * 0.5f, 102, z + 0.02f, 0.36f, 0.36f, white, true);
                    break;
                }
                case SET_BRIGHTNESS: {
                    drawDynText("Appuyez sur A pour regler la luminosite", SCREEN_BOT_WIDTH * 0.5f, 58, z + 0.02f, 0.40f, 0.40f, gray, true);
                    char buf[64];
                    snprintf(buf, sizeof(buf), "Niveau : %s", quick_getBrightnessName());
                    drawDynText(buf, SCREEN_BOT_WIDTH * 0.5f, 78, z + 0.02f, 0.42f, 0.42f, accentColor, true);
                    drawDynText("Controle materiel direct du retroeclairage (1 a 5).", SCREEN_BOT_WIDTH * 0.5f, 102, z + 0.02f, 0.36f, 0.36f, white, true);
                    break;
                }
                case SET_3D_MODE: {
                    drawDynText("Appuyez sur A pour regler l'affichage 3D", SCREEN_BOT_WIDTH * 0.5f, 58, z + 0.02f, 0.40f, 0.40f, gray, true);
                    char buf[64];
                    snprintf(buf, sizeof(buf), "Mode : %s", quick_get3DModeName());
                    drawDynText(buf, SCREEN_BOT_WIDTH * 0.5f, 78, z + 0.02f, 0.42f, 0.42f, accentColor, true);
                    drawDynText("Normal (curseur 3D) / 2D Force / 3D Inversee.", SCREEN_BOT_WIDTH * 0.5f, 102, z + 0.02f, 0.36f, 0.36f, white, true);
                    break;
                }
                case SET_GOTO_HOME_MENU:
                    drawDynText("Retourne proprement au Menu Home Nintendo", SCREEN_BOT_WIDTH * 0.5f, 65, z + 0.02f, 0.42f, 0.42f, gray, true);
                    break;
                case SET_REBOOT:
                    drawDynText("Redemarre completement la console", SCREEN_BOT_WIDTH * 0.5f, 65, z + 0.02f, 0.42f, 0.42f, gray, true);
                    break;
            }
        }
    } else if (cat == CAT_SD) {
        SdFileEntry *e = sd_explorer_getEntry(item);
        if (e) {
            float bigScale = 2.0f;
            float ix = (SCREEN_BOT_WIDTH - ITEM_ICON_BASE_SIZE * bigScale) * 0.5f;

            if (e->type == SD_ENTRY_DIR && s_iconsSheet) {
                C2D_Image img = C2D_SpriteSheetGetImage(s_iconsSheet, icons_sheet_item_folder_idx);
                C2D_DrawImageAt(img, ix, 22, z + 0.02f, NULL, 0.9f, 0.9f);
                s_c2dDrawCalls++;
            } else if (e->hasIcon) {
                float s = bigScale;
                if (e->iconSubTex && e->iconSubTex->width == 32) {
                    s *= (48.0f / 32.0f);
                }
                C2D_DrawRectSolid(ix + 3, 25, z + 0.01f, ITEM_ICON_BASE_SIZE * bigScale, ITEM_ICON_BASE_SIZE * bigScale,
                                  C2D_Color32(0, 0, 0, 0x66));
                C2D_DrawImageAt(e->iconImage, ix, 22, z + 0.02f, NULL, s, s);
                s_c2dDrawCalls += 2;
            } else if (s_iconsSheet) {
                size_t sp = (e->type == SD_ENTRY_3DSX) ? icons_sheet_item_3dsx_idx : icons_sheet_item_nds_idx;
                C2D_Image img = C2D_SpriteSheetGetImage(s_iconsSheet, sp);
                C2D_DrawImageAt(img, ix, 22, z + 0.02f, NULL, 0.9f, 0.9f);
                s_c2dDrawCalls++;
            }

            float textY = 126;
            drawDynText(e->name, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.48f, 0.48f, white, true);
            textY += 18;

            if (e->subname[0]) {
                drawDynText(e->subname, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.40f, 0.40f, gray, true);
                textY += 16;
            }

            char pathStr[320];
            snprintf(pathStr, sizeof(pathStr), "Emplacement : %s", e->fullPath);
            drawDynText(pathStr, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.33f, 0.33f, gray, true);
            textY += 14;

            char sortStr[64];
            snprintf(sortStr, sizeof(sortStr), "[X] Mode de tri : %s", sd_explorer_getSortModeName());
            drawDynText(sortStr, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.35f, 0.35f, accentColor, true);
        }
    } else if (cat == CAT_FAVORITES) {
        FavoriteItem *fav = favorites_get(item);
        if (fav) {
            float bigScale = 2.0f;
            float ix = (SCREEN_BOT_WIDTH - ITEM_ICON_BASE_SIZE * bigScale) * 0.5f;

            if (fav->hasIcon) {
                float s = bigScale;
                if (fav->iconSubTex && fav->iconSubTex->width == 32) {
                    s *= (48.0f / 32.0f);
                }
                C2D_DrawRectSolid(ix + 3, 25, z + 0.01f, ITEM_ICON_BASE_SIZE * bigScale, ITEM_ICON_BASE_SIZE * bigScale,
                                  C2D_Color32(0, 0, 0, 0x66));
                C2D_DrawImageAt(fav->iconImage, ix, 22, z + 0.02f, NULL, s, s);
                s_c2dDrawCalls += 2;
            } else if (s_iconsSheet) {
                size_t sp = (fav->type == FAV_SD_3DSX) ? icons_sheet_item_3dsx_idx :
                            ((fav->type == FAV_SD_NDS) ? icons_sheet_item_nds_idx : icons_sheet_cat_games_idx);
                C2D_Image img = C2D_SpriteSheetGetImage(s_iconsSheet, sp);
                C2D_DrawImageAt(img, ix, 22, z + 0.02f, NULL, 0.9f, 0.9f);
                s_c2dDrawCalls++;
            }

            float textY = 126;
            drawDynText(fav->name, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.48f, 0.48f, white, true);
            textY += 18;

            if (fav->subname[0]) {
                drawDynText(fav->subname, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.40f, 0.40f, gray, true);
                textY += 16;
            }

            const char *typ = (fav->type == FAV_SD_3DSX) ? "Format : Executable 3DSX" :
                              ((fav->type == FAV_SD_NDS) ? "Format : ROM Nintendo DS" : "Format : Titre 3DS Installe");
            drawDynText(typ, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.35f, 0.35f, gray, true);
            textY += 14;

            drawDynText("[Y] Retirer des favoris", SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.35f, 0.35f, accentColor, true);
        }
    } else {
        TitleEntry *e = getEntryForCatItem(cat, item);
        if (e) {
            if (e->hasIcon) {
                float bigScale = 2.0f;
                float ix = (SCREEN_BOT_WIDTH - ITEM_ICON_BASE_SIZE * bigScale) * 0.5f;

                /* Drop shadow under big bottom icon */
                C2D_DrawRectSolid(ix + 3, 25, z + 0.01f, ITEM_ICON_BASE_SIZE * bigScale, ITEM_ICON_BASE_SIZE * bigScale,
                                  C2D_Color32(0, 0, 0, 0x66));
                s_c2dDrawCalls++;

                C2D_DrawImageAt(e->iconImage, ix, 22, z + 0.02f, NULL, bigScale, bigScale);
                s_c2dDrawCalls++;
            }

            float textY = 126;
            drawDynText(e->name, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.48f, 0.48f, white, true);
            textY += 18;

            if (e->publisher[0]) {
                drawDynText(e->publisher, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.40f, 0.40f, gray, true);
                textY += 16;
            }

            char tidStr[48];
            snprintf(tidStr, sizeof(tidStr), "Title ID: %08lX-%08lX",
                     (unsigned long)(e->titleId >> 32),
                     (unsigned long)(e->titleId & 0xFFFFFFFF));
            drawDynText(tidStr, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.35f, 0.35f, gray, true);
            textY += 14;

            const char *mediaStr;
            if (e->mediaType == MEDIATYPE_GAME_CARD) mediaStr = "Support : Cartouche";
            else if (e->isDSiWare)                   mediaStr = "Support : NAND (DSiWare)";
            else                                     mediaStr = "Support : Carte SD";
            drawDynText(mediaStr, SCREEN_BOT_WIDTH * 0.5f, textY, z + 0.02f, 0.35f, 0.35f, gray, true);
        }
    }

    /* ── Touch screen buttons ── */
    float btnY = 200;
    float btnH = 30;

    /* [A] Lancer */
    C2D_DrawRectSolid(10, btnY, z + 0.02f, 70, btnH, C2D_Color32(0x28, 0x3C, 0x64, 0xFF));
    C2D_DrawText(&s_txtBtnLaunch, C2D_WithColor, 14, btnY + 7, z + 0.03f, 0.38f, 0.38f, white);
    s_c2dDrawCalls += 2;

    /* [X] Options */
    C2D_DrawRectSolid(86, btnY, z + 0.02f, 72, btnH, C2D_Color32(0x24, 0x48, 0x58, 0xFF));
    C2D_DrawText(&s_txtBtnOptions, C2D_WithColor, 90, btnY + 7, z + 0.03f, 0.38f, 0.38f, white);
    s_c2dDrawCalls += 2;

    /* [Y] Favori */
    C2D_DrawRectSolid(164, btnY, z + 0.02f, 70, btnH, C2D_Color32(0x38, 0x30, 0x58, 0xFF));
    C2D_DrawText(&s_txtBtnFav, C2D_WithColor, 168, btnY + 7, z + 0.03f, 0.38f, 0.38f, white);
    s_c2dDrawCalls += 2;

    /* [SEL] Debug */
    u32 dbgBtnClr = s_showDebugHud ? C2D_Color32(0x18, 0x55, 0x44, 0xFF) : C2D_Color32(0x40, 0x44, 0x54, 0xFF);
    C2D_DrawRectSolid(240, btnY, z + 0.02f, 70, btnH, dbgBtnClr);
    C2D_DrawText(&s_txtBtnDebug, C2D_WithColor, 244, btnY + 7, z + 0.03f, 0.38f, 0.38f, white);
    s_c2dDrawCalls += 2;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Public Render APIs
 * ═══════════════════════════════════════════════════════════════════════════ */

void xmb_renderTopEye(C3D_RenderTarget *target, float eyeSign, float slider)
{
    /* 3D Mode Setting */
    Mode3DSetting mode3D = quick_get3DMode();
    if (mode3D == MODE_3D_FORCE_2D) {
        slider = 0.0f;
    } else if (mode3D == MODE_3D_INVERTED) {
        eyeSign = -eyeSign;
    }

    s_c2dDrawCalls = 0;
    C2D_TextBufClear(s_dynTextBuf);

    C2D_TargetClear(target, C2D_Color32(0, 0, 0, 0xFF));
    C2D_SceneBegin(target);

    float waveParallax = PARALLAX_WAVES * slider * eyeSign;
    float statusParallax = PARALLAX_BASE * slider * eyeSign;
    float overlayParallax = PARALLAX_OVERLAY * slider * eyeSign;

    /* Background gradient */
    wave_renderBackground(0.0f);
    s_c2dDrawCalls += 2;

    /* Dynamic volumetric ribbons (PICA200 Gouraud shading) */
    s_c2dDrawCalls += wave_renderRibbons(0.1f, waveParallax);

    drawStatusBar(0.5f, statusParallax);
    drawItemList(0.6f, slider, eyeSign);
    drawCategoryIcons(0.7f, slider, eyeSign);
    drawToast(0.85f, overlayParallax);
    drawEmergencyExitOverlay(0.95f, overlayParallax);

    /* Options Submenu & Info Modal */
    options_menu_render(target, slider, eyeSign);

    drawDebugOverlay(0.98f);
}

void xmb_renderTop(C3D_RenderTarget *target)
{
    xmb_renderTopEye(target, 0.0f, 0.0f);
}

void xmb_renderBottom(C3D_RenderTarget *target)
{
    C2D_TargetClear(target, C2D_Color32(0, 0, 0, 0xFF));
    C2D_SceneBegin(target);

    drawBottomPanel(0.0f);
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Loading Screen (used during initial title scan & large folder opening)
 * ═══════════════════════════════════════════════════════════════════════════ */

static C3D_RenderTarget *s_loadingTopTarget = NULL;
static C3D_RenderTarget *s_loadingBotTarget = NULL;

void xmb_setLoadingTargets(C3D_RenderTarget *top, C3D_RenderTarget *bot)
{
    s_loadingTopTarget = top;
    s_loadingBotTarget = bot;
}

void xmb_renderLoadingCustom(const char *header, const char *sub,
                            int current, int total, const char *itemName)
{
    if (!s_loadingTopTarget || !s_loadingBotTarget) return;

    C2D_TextBufClear(s_dynTextBuf);

    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TargetClear(s_loadingTopTarget, C2D_Color32(0x10, 0x10, 0x20, 0xFF));
    C2D_SceneBegin(s_loadingTopTarget);

    wave_renderBackground(0.0f);

    drawDynText(header ? header : "XMB3DS", SCREEN_TOP_WIDTH * 0.5f, 55, 0.5f, 0.85f, 0.85f,
                C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF), true);
    drawDynText(sub ? sub : "Chargement en cours...", SCREEN_TOP_WIDTH * 0.5f, 95, 0.5f, 0.44f, 0.44f,
                C2D_Color32(0xDD, 0xDD, 0xDD, 0xFF), true);

    float barW = 240.0f;
    float barH = 10.0f;
    float barX = (SCREEN_TOP_WIDTH - barW) * 0.5f;
    float barY = 135.0f;

    float ratio = (total > 0) ? ((float)current / (float)total) : 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;

    C2D_DrawRectSolid(barX, barY, 0.5f, barW, barH, C2D_Color32(0x30, 0x30, 0x48, 0xFF));
    C2D_DrawRectSolid(barX, barY, 0.51f, barW * ratio, barH, wave_getAccentColor());

    if (itemName && itemName[0]) {
        char buf[96];
        if (total > 0) {
            snprintf(buf, sizeof(buf), "[%d/%d] %s", current, total, itemName);
        } else {
            snprintf(buf, sizeof(buf), "%s", itemName);
        }
        drawDynText(buf, SCREEN_TOP_WIDTH * 0.5f, 160, 0.5f, 0.38f, 0.38f,
                    C2D_Color32(0xAA, 0xAA, 0xAA, 0xFF), true);
    }

    C2D_TargetClear(s_loadingBotTarget, C2D_Color32(0x10, 0x10, 0x18, 0xFF));
    C2D_SceneBegin(s_loadingBotTarget);
    drawDynText("Chargement des icones & métadonnées...", SCREEN_BOT_WIDTH * 0.5f, 110, 0.5f, 0.42f, 0.42f,
                C2D_Color32(0x88, 0x88, 0x88, 0xFF), true);

    C3D_FrameEnd(0);
}

void xmb_renderLoading(C3D_RenderTarget *top, C3D_RenderTarget *bot,
                       int current, int total, const char *titleName)
{
    s_loadingTopTarget = top;
    s_loadingBotTarget = bot;
    xmb_renderLoadingCustom("XMB3DS", "Chargement des titres...", current, total, titleName);
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Query State
 * ═══════════════════════════════════════════════════════════════════════════ */

void xmb_requestLaunch(u64 titleId, FS_MediaType mediaType)
{
    s_launchTid   = titleId;
    s_launchMedia = mediaType;
    s_wantLaunch  = true;
}

bool xmb_shouldLaunchTitle(u64 *outTid, FS_MediaType *outMedia)
{
    if (!s_wantLaunch) return false;
    *outTid   = s_launchTid;
    *outMedia = s_launchMedia;
    s_wantLaunch = false;
    return true;
}

bool xmb_shouldQuit(void)
{
    return s_wantQuit;
}
