/*
 * XMB3DS - options_menu.c
 * Options Submenu, Detailed Info Modal & Quick Settings
 */

#include "options_menu.h"
#include "audio.h"
#include "wave.h"
#include "installer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ── Quick Settings State ── */
static int           s_brightness = 4;
static Mode3DSetting s_mode3D     = MODE_3D_NORMAL;

/* ── Menu State ── */
static bool           s_isOpen          = false;
static float          s_animX           = 1.0f; /* 1.0 = hidden offscreen right, 0.0 = fully open */
static int            s_curIndex        = 0;
static int            s_itemCount       = 0;
static OptionMenuItem s_items[OPTIONS_MAX_ACTIONS];
static int            s_targetCat       = 0;
static int            s_targetItem      = 0;

/* ── Info Modal State ── */
static bool           s_infoModalOpen   = false;
static char           s_infoTitle[64]   = {0};
static char           s_infoPublisher[64] = {0};
static char           s_infoType[48]    = {0};
static char           s_infoTid[32]     = {0};
static char           s_infoSize[32]    = {0};
static char           s_infoPath[256]   = {0};

/* Forward declarations */
static void buildMenuForTarget(int cat, int item);
static void buildInfoModal(int cat, int item);

/* Dynamic text buffer */
static C2D_TextBuf s_optTextBuf = NULL;

static inline void safeCopy(char *dst, const char *src, size_t maxLen) {
    if (!dst || maxLen == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t l = strlen(src);
    if (l >= maxLen) l = maxLen - 1;
    memcpy(dst, src, l);
    dst[l] = '\0';
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Lifecycle
 * ═══════════════════════════════════════════════════════════════════════════ */

void options_menu_init(void) {
    s_isOpen = false;
    s_animX = 1.0f;
    s_curIndex = 0;
    s_itemCount = 0;
    s_infoModalOpen = false;

    if (!s_optTextBuf) {
        s_optTextBuf = C2D_TextBufNew(2048);
    }

    /* Initialize Hardware Brightness */
    u32 b = 4;
    if (R_SUCCEEDED(GSPLCD_GetBrightness(GSPLCD_SCREEN_TOP, &b))) {
        s_brightness = (int)b;
        if (s_brightness < 1) s_brightness = 1;
        if (s_brightness > 5) s_brightness = 5;
    }
}

void options_menu_free(void) {
    if (s_optTextBuf) {
        C2D_TextBufDelete(s_optTextBuf);
        s_optTextBuf = NULL;
    }
    s_isOpen = false;
    s_infoModalOpen = false;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Quick Settings Implementation
 * ═══════════════════════════════════════════════════════════════════════════ */

int quick_getBrightness(void) {
    return s_brightness;
}

void quick_setBrightness(int level) {
    if (level < 1) level = 1;
    if (level > 5) level = 5;
    s_brightness = level;
    GSPLCD_SetBrightness(GSPLCD_SCREEN_BOTH, (u32)s_brightness);
}

void quick_cycleBrightness(void) {
    s_brightness = (s_brightness % 5) + 1;
    GSPLCD_SetBrightness(GSPLCD_SCREEN_BOTH, (u32)s_brightness);
}

const char *quick_getBrightnessName(void) {
    switch (s_brightness) {
        case 1: return "1 (Eco)";
        case 2: return "2 (Faible)";
        case 3: return "3 (Moyen)";
        case 4: return "4 (Normal)";
        case 5: return "5 (Max)";
        default: return "4 (Normal)";
    }
}

Mode3DSetting quick_get3DMode(void) {
    return s_mode3D;
}

void quick_set3DMode(Mode3DSetting mode) {
    if (mode < MODE_3D_COUNT) {
        s_mode3D = mode;
    }
}

void quick_cycle3DMode(void) {
    s_mode3D = (Mode3DSetting)((s_mode3D + 1) % MODE_3D_COUNT);
}

const char *quick_get3DModeName(void) {
    switch (s_mode3D) {
        case MODE_3D_NORMAL:   return "3D Normal";
        case MODE_3D_FORCE_2D: return "Forcer 2D";
        case MODE_3D_INVERTED: return "3D Inverse";
        default:               return "3D Normal";
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Menu Construction
 * ═══════════════════════════════════════════════════════════════════════════ */

static void addMenuItem(OptionActionId id, const char *label, const char *val) {
    if (s_itemCount >= OPTIONS_MAX_ACTIONS) return;
    OptionMenuItem *it = &s_items[s_itemCount++];
    it->id = id;
    safeCopy(it->label, label, sizeof(it->label));
    if (val && val[0]) {
        safeCopy(it->valueStr, val, sizeof(it->valueStr));
    } else {
        it->valueStr[0] = '\0';
    }
}

static void buildMenuForTarget(int cat, int item) {
    s_itemCount = 0;
    s_targetCat = cat;
    s_targetItem = item;

    if (cat == CAT_SETTINGS) {
        addMenuItem(OPT_ACTION_START,        "Modifier option",  "");
        addMenuItem(OPT_ACTION_BRIGHTNESS,   "Luminosite",       quick_getBrightnessName());
        addMenuItem(OPT_ACTION_VOLUME,       "Volume sonore",    audio_getVolumeName(audio_getVolume()));
        addMenuItem(OPT_ACTION_WAVE_QUALITY, "Qualite vague",    wave_getQualityName(wave_getQuality()));
        addMenuItem(OPT_ACTION_3D_MODE,      "Mode 3D",          quick_get3DModeName());
        addMenuItem(OPT_ACTION_INFO,         "Informations",     "");
        addMenuItem(OPT_ACTION_CLOSE,        "Fermer",           "");
    } else if (cat == CAT_CARTRIDGE || cat == CAT_GAMES) {
        TitleEntry *e = (cat == CAT_CARTRIDGE) ? titles_getCartridge() : titles_getEntry(item);
        addMenuItem(OPT_ACTION_START, "Demarrer", "");
        if (e) {
            bool isFav = favorites_hasInstalled(e->titleId);
            addMenuItem(OPT_ACTION_FAVORITE_TOGGLE, isFav ? "Retirer favori" : "Ajouter favori", isFav ? "(*)" : "");
        }
        addMenuItem(OPT_ACTION_INFO,       "Informations",  "");
        addMenuItem(OPT_ACTION_BRIGHTNESS, "Luminosite",    quick_getBrightnessName());
        addMenuItem(OPT_ACTION_VOLUME,     "Volume sonore", audio_getVolumeName(audio_getVolume()));
        addMenuItem(OPT_ACTION_CLOSE,      "Fermer",        "");
    } else if (cat == CAT_SD) {
        SdFileEntry *e = sd_explorer_getEntry(item);
        if (e && e->type == SD_ENTRY_DIR) {
            addMenuItem(OPT_ACTION_START,       "Ouvrir dossier", "");
            addMenuItem(OPT_ACTION_SORT_CHANGE, "Mode de tri",    sd_explorer_getSortModeName());
            addMenuItem(OPT_ACTION_INFO,        "Informations",   "");
            addMenuItem(OPT_ACTION_CLOSE,       "Fermer",         "");
        } else {
            addMenuItem(OPT_ACTION_START, "Demarrer", "");
            if (e) {
                bool isFav = favorites_hasPath(e->fullPath);
                addMenuItem(OPT_ACTION_FAVORITE_TOGGLE, isFav ? "Retirer favori" : "Ajouter favori", isFav ? "(*)" : "");
            }
            addMenuItem(OPT_ACTION_SORT_CHANGE, "Mode de tri",    sd_explorer_getSortModeName());
            addMenuItem(OPT_ACTION_INFO,        "Informations",   "");
            addMenuItem(OPT_ACTION_BRIGHTNESS,  "Luminosite",     quick_getBrightnessName());
            addMenuItem(OPT_ACTION_VOLUME,      "Volume sonore",  audio_getVolumeName(audio_getVolume()));
            addMenuItem(OPT_ACTION_CLOSE,       "Fermer",         "");
        }
    } else if (cat == CAT_FAVORITES) {
        addMenuItem(OPT_ACTION_START,           "Demarrer",       "");
        addMenuItem(OPT_ACTION_FAVORITE_TOGGLE, "Retirer favori", "(*)");
        addMenuItem(OPT_ACTION_INFO,            "Informations",   "");
        addMenuItem(OPT_ACTION_BRIGHTNESS,      "Luminosite",     quick_getBrightnessName());
        addMenuItem(OPT_ACTION_VOLUME,          "Volume sonore",  audio_getVolumeName(audio_getVolume()));
        addMenuItem(OPT_ACTION_CLOSE,           "Fermer",         "");
    }

    if (s_curIndex >= s_itemCount) {
        s_curIndex = s_itemCount > 0 ? s_itemCount - 1 : 0;
    }
}

static void buildInfoModal(int cat, int item) {
    s_infoTitle[0]     = '\0';
    s_infoPublisher[0] = '\0';
    s_infoType[0]      = '\0';
    s_infoTid[0]       = '\0';
    s_infoSize[0]      = '\0';
    s_infoPath[0]      = '\0';

    if (cat == CAT_SETTINGS) {
        safeCopy(s_infoTitle, "Parametres XMB3DS", sizeof(s_infoTitle));
        safeCopy(s_infoPublisher, "Lazy-BOT19", sizeof(s_infoPublisher));
        safeCopy(s_infoType, "Configuration Systeme", sizeof(s_infoType));
        safeCopy(s_infoTid, "000400000F800100", sizeof(s_infoTid));
        safeCopy(s_infoSize, "Memoire RAM 64 MB", sizeof(s_infoSize));
        safeCopy(s_infoPath, "sdmc:/3ds/XMB3DS/XMB3DS.cia", sizeof(s_infoPath));
    } else if (cat == CAT_CARTRIDGE || cat == CAT_GAMES) {
        TitleEntry *e = (cat == CAT_CARTRIDGE) ? titles_getCartridge() : titles_getEntry(item);
        if (e) {
            safeCopy(s_infoTitle, e->name, sizeof(s_infoTitle));
            safeCopy(s_infoPublisher, e->publisher[0] ? e->publisher : "Nintendo", sizeof(s_infoPublisher));
            if (e->mediaType == MEDIATYPE_GAME_CARD) {
                safeCopy(s_infoType, e->isDSiWare ? "Cartouche Nintendo DS" : "Jeu Cartouche 3DS (CTR)", sizeof(s_infoType));
            } else if (e->isDSiWare) {
                safeCopy(s_infoType, "Jeu DSiWare (NAND)", sizeof(s_infoType));
            } else {
                safeCopy(s_infoType, "Jeu Nintendo 3DS (SD)", sizeof(s_infoType));
            }
            snprintf(s_infoTid, sizeof(s_infoTid), "%016llX", (unsigned long long)e->titleId);
            safeCopy(s_infoSize, "Support installe", sizeof(s_infoSize));
            safeCopy(s_infoPath, (e->mediaType == MEDIATYPE_GAME_CARD) ? "Port Slot-1" : "sdmc:/Nintendo 3DS/", sizeof(s_infoPath));
        }
    } else if (cat == CAT_SD) {
        SdFileEntry *e = sd_explorer_getEntry(item);
        if (e) {
            safeCopy(s_infoTitle, e->name, sizeof(s_infoTitle));
            safeCopy(s_infoPublisher, e->subname[0] ? e->subname : "Homebrew SD", sizeof(s_infoPublisher));
            if (e->type == SD_ENTRY_DIR) {
                safeCopy(s_infoType, "Dossier SD", sizeof(s_infoType));
            } else if (e->type == SD_ENTRY_3DSX) {
                safeCopy(s_infoType, "Application Homebrew (.3dsx)", sizeof(s_infoType));
            } else if (e->type == SD_ENTRY_NDS) {
                safeCopy(s_infoType, "ROM Nintendo DS (.nds)", sizeof(s_infoType));
            } else {
                safeCopy(s_infoType, "Fichier SD", sizeof(s_infoType));
            }
            safeCopy(s_infoTid, "N/A (Fichier direct)", sizeof(s_infoTid));
            if (e->fileSize > 1024 * 1024) {
                snprintf(s_infoSize, sizeof(s_infoSize), "%.2f Mo", (double)e->fileSize / (1024.0 * 1024.0));
            } else {
                snprintf(s_infoSize, sizeof(s_infoSize), "%llu Ko", (unsigned long long)(e->fileSize / 1024));
            }
            safeCopy(s_infoPath, e->fullPath, sizeof(s_infoPath));
        }
    } else if (cat == CAT_FAVORITES) {
        FavoriteItem *fav = favorites_get(item);
        if (fav) {
            safeCopy(s_infoTitle, fav->name, sizeof(s_infoTitle));
            safeCopy(s_infoPublisher, fav->subname[0] ? fav->subname : "Favori XMB", sizeof(s_infoPublisher));
            if (fav->type == FAV_3DS_INSTALLED) {
                safeCopy(s_infoType, "Favori : Jeu 3DS installe", sizeof(s_infoType));
                snprintf(s_infoTid, sizeof(s_infoTid), "%016llX", (unsigned long long)fav->titleId);
                safeCopy(s_infoPath, "Titre installe", sizeof(s_infoPath));
            } else if (fav->type == FAV_SD_3DSX) {
                safeCopy(s_infoType, "Favori : Homebrew .3dsx", sizeof(s_infoType));
                safeCopy(s_infoTid, "N/A", sizeof(s_infoTid));
                safeCopy(s_infoPath, fav->path, sizeof(s_infoPath));
            } else {
                safeCopy(s_infoType, "Favori : ROM NDS .nds", sizeof(s_infoType));
                safeCopy(s_infoTid, "N/A", sizeof(s_infoTid));
                safeCopy(s_infoPath, fav->path, sizeof(s_infoPath));
            }
            safeCopy(s_infoSize, "Favori rapide", sizeof(s_infoSize));
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  State & Input
 * ═══════════════════════════════════════════════════════════════════════════ */

bool options_menu_isOpen(void) {
    return s_isOpen || (s_animX < 0.99f);
}

bool options_menu_isInfoModalOpen(void) {
    return s_infoModalOpen;
}

void options_menu_open(int curCat, int curItem) {
    s_isOpen = true;
    s_infoModalOpen = false;
    s_curIndex = 0;
    buildMenuForTarget(curCat, curItem);
}

void options_menu_close(void) {
    s_isOpen = false;
    s_infoModalOpen = false;
}

void options_menu_update(float dt) {
    /* Smooth Spring / Exponential Slide Animation */
    float target = s_isOpen ? 0.0f : 1.0f;
    s_animX += (target - s_animX) * fminf(1.0f, dt * OPTIONS_MENU_ANIM_SPEED);
    if (!s_isOpen && s_animX > 0.99f) {
        s_animX = 1.0f;
    }
}

/* External trigger references in xmb_ui.c */
extern void xmb_triggerItemActivation(int cat, int item);
extern void xmb_showToast(const char *msg);

bool options_menu_handleInput(u32 kDown, u32 kHeld) {
    (void)kHeld;

    /* ── Info Modal is Active ── */
    if (s_infoModalOpen) {
        if ((kDown & KEY_B) || (kDown & KEY_A) || (kDown & KEY_X)) {
            s_infoModalOpen = false;
            audio_play(SOUND_CANCEL);
        }
        return true;
    }

    if (!s_isOpen) return false;

    /* ── Close on B, X (Triangle), or START ── */
    if ((kDown & KEY_B) || (kDown & KEY_X)) {
        options_menu_close();
        audio_play(SOUND_CANCEL);
        return true;
    }

    /* ── Navigation (Up / Down) ── */
    if (kDown & KEY_UP) {
        if (s_itemCount > 0) {
            s_curIndex = (s_curIndex - 1 + s_itemCount) % s_itemCount;
            audio_play(SOUND_CURSOR);
        }
        return true;
    }
    if (kDown & KEY_DOWN) {
        if (s_itemCount > 0) {
            s_curIndex = (s_curIndex + 1) % s_itemCount;
            audio_play(SOUND_CURSOR);
        }
        return true;
    }

    /* ── A button: Action ── */
    if (kDown & KEY_A) {
        if (s_curIndex < 0 || s_curIndex >= s_itemCount) return true;
        OptionActionId act = s_items[s_curIndex].id;

        switch (act) {
            case OPT_ACTION_START:
                options_menu_close();
                audio_play(SOUND_DECIDE);
                xmb_triggerItemActivation(s_targetCat, s_targetItem);
                break;

            case OPT_ACTION_FAVORITE_TOGGLE:
                audio_play(SOUND_DECIDE);
                if (s_targetCat == CAT_CARTRIDGE || s_targetCat == CAT_GAMES) {
                    TitleEntry *e = (s_targetCat == CAT_CARTRIDGE) ? titles_getCartridge() : titles_getEntry(s_targetItem);
                    if (e) {
                        if (favorites_hasInstalled(e->titleId)) {
                            favorites_removeInstalled(e->titleId);
                            xmb_showToast("Retire des favoris");
                        } else {
                            favorites_addInstalled(e->titleId, e->mediaType, e->name, e->publisher);
                            xmb_showToast("Ajoute aux favoris (*)");
                        }
                    }
                } else if (s_targetCat == CAT_SD) {
                    SdFileEntry *e = sd_explorer_getEntry(s_targetItem);
                    if (e && e->type != SD_ENTRY_DIR) {
                        FavItemType ft = (e->type == SD_ENTRY_3DSX) ? FAV_SD_3DSX : FAV_SD_NDS;
                        if (favorites_hasPath(e->fullPath)) {
                            favorites_removePath(e->fullPath);
                            xmb_showToast("Retire des favoris");
                        } else {
                            favorites_addSdFile(ft, e->fullPath, e->name, e->subname);
                            xmb_showToast("Ajoute aux favoris (*)");
                        }
                    }
                } else if (s_targetCat == CAT_FAVORITES) {
                    favorites_remove(s_targetItem);
                    xmb_showToast("Retire des favoris");
                }
                buildMenuForTarget(s_targetCat, s_targetItem);
                break;

            case OPT_ACTION_INFO:
                audio_play(SOUND_DECIDE);
                buildInfoModal(s_targetCat, s_targetItem);
                s_infoModalOpen = true;
                break;

            case OPT_ACTION_SORT_CHANGE:
                audio_play(SOUND_DECIDE);
                sd_explorer_cycleSortMode();
                buildMenuForTarget(s_targetCat, s_targetItem);
                break;

            case OPT_ACTION_BRIGHTNESS:
                audio_play(SOUND_DECIDE);
                quick_cycleBrightness();
                buildMenuForTarget(s_targetCat, s_targetItem);
                break;

            case OPT_ACTION_VOLUME: {
                audio_play(SOUND_DECIDE);
                AudioVolumeLevel v = (AudioVolumeLevel)((audio_getVolume() + 1) % AUDIO_VOL_COUNT);
                audio_setVolume(v);
                buildMenuForTarget(s_targetCat, s_targetItem);
                break;
            }

            case OPT_ACTION_WAVE_QUALITY: {
                audio_play(SOUND_DECIDE);
                WaveQuality q = (WaveQuality)((wave_getQuality() + 1) % WAVE_QUALITY_COUNT);
                wave_setQuality(q);
                buildMenuForTarget(s_targetCat, s_targetItem);
                break;
            }

            case OPT_ACTION_3D_MODE:
                audio_play(SOUND_DECIDE);
                quick_cycle3DMode();
                buildMenuForTarget(s_targetCat, s_targetItem);
                break;

            case OPT_ACTION_CLOSE:
                audio_play(SOUND_CANCEL);
                options_menu_close();
                break;

            default:
                break;
        }
        return true;
    }

    return true;
}

/* ═══════════════════════════════════════════════════════════════════════════
 *  Rendering
 * ═══════════════════════════════════════════════════════════════════════════ */

static void drawText(const char *str, float x, float y, float z, float sx, float sy, u32 clr) {
    if (!str || !s_optTextBuf) return;
    C2D_Text text;
    C2D_TextBufClear(s_optTextBuf);
    C2D_TextParse(&text, s_optTextBuf, str);
    C2D_TextOptimize(&text);
    C2D_DrawText(&text, C2D_WithColor, x, y, z, sx, sy, clr);
}

void options_menu_render(C3D_RenderTarget *target, float slider, float eyeSign) {
    (void)target;

    /* ── Render Side Menu ── */
    if (s_animX < 0.99f) {
        float panelW = OPTIONS_MENU_WIDTH;
        float panelX = 400.0f - panelW * (1.0f - s_animX);
        float z = 0.75f;
        float parallax = 3.0f * slider * eyeSign;

        /* Semi-transparent Dark Glass Background */
        C2D_DrawRectSolid(panelX + parallax, 0, z, panelW, 240,
                          C2D_Color32(14, 17, 24, 238));

        /* Glowing Border / Divider Line */
        C2D_DrawRectSolid(panelX + parallax, 0, z + 0.01f, 1.5f, 240,
                          C2D_Color32(255, 255, 255, 75));

        /* Header: "OPTIONS" */
        drawText("OPTIONS", panelX + 16 + parallax, 16, z + 0.02f, 0.50f, 0.50f,
                 C2D_Color32(255, 255, 255, 255));

        /* Horizontal Divider under header */
        C2D_DrawRectSolid(panelX + 14 + parallax, 36, z + 0.01f, panelW - 28, 1.0f,
                          C2D_Color32(255, 255, 255, 45));

        /* Items */
        float startY = 46.0f;
        for (int i = 0; i < s_itemCount; i++) {
            float itemY = startY + i * OPTIONS_ITEM_HEIGHT;
            bool focused = (i == s_curIndex);

            if (focused) {
                /* Selection highlight bar */
                C2D_DrawRectSolid(panelX + 8 + parallax, itemY - 2, z + 0.01f, panelW - 16, OPTIONS_ITEM_HEIGHT,
                                  C2D_Color32(255, 255, 255, 48));
                /* Gold accent marker */
                C2D_DrawRectSolid(panelX + 8 + parallax, itemY - 2, z + 0.02f, 3.0f, OPTIONS_ITEM_HEIGHT,
                                  C2D_Color32(255, 215, 60, 255));
            }

            u32 lblClr = focused ? C2D_Color32(255, 255, 255, 255) : C2D_Color32(185, 190, 202, 220);
            drawText(s_items[i].label, panelX + 18 + parallax, itemY, z + 0.02f, 0.40f, 0.40f, lblClr);

            if (s_items[i].valueStr[0] != '\0') {
                u32 valClr = focused ? C2D_Color32(255, 225, 120, 255) : C2D_Color32(140, 150, 170, 200);
                drawText(s_items[i].valueStr, panelX + 18 + parallax, itemY + 11.0f, z + 0.02f, 0.32f, 0.32f, valClr);
            }
        }

        /* Footer Hint */
        drawText("[B] Fermer  [A] Valider", panelX + 14 + parallax, 222, z + 0.02f, 0.33f, 0.33f,
                 C2D_Color32(130, 140, 155, 180));
    }

    /* ── Render Detailed Information Modal ── */
    if (s_infoModalOpen) {
        float z = 0.88f;
        float parallax = 4.5f * slider * eyeSign;

        /* Dark Backdrop dimming */
        C2D_DrawRectSolid(0, 0, z - 0.02f, 400, 240, C2D_Color32(0, 0, 0, 195));

        /* Modal Dialog Box (330 x 185, centered at X=35, Y=27) */
        float bx = 35.0f + parallax;
        float by = 25.0f;
        float bw = 330.0f;
        float bh = 190.0f;

        /* Dialog background */
        C2D_DrawRectSolid(bx, by, z - 0.01f, bw, bh, C2D_Color32(20, 24, 34, 250));

        /* Glowing Border */
        C2D_DrawRectSolid(bx, by, z, bw, 1.5f, C2D_Color32(255, 255, 255, 80));
        C2D_DrawRectSolid(bx, by + bh - 1.5f, z, bw, 1.5f, C2D_Color32(255, 255, 255, 80));
        C2D_DrawRectSolid(bx, by, z, 1.5f, bh, C2D_Color32(255, 255, 255, 80));
        C2D_DrawRectSolid(bx + bw - 1.5f, by, z, 1.5f, bh, C2D_Color32(255, 255, 255, 80));

        /* Title Header */
        drawText("INFORMATIONS DETAILLEES", bx + 16, by + 12, z + 0.01f, 0.48f, 0.48f,
                 C2D_Color32(255, 215, 60, 255));
        C2D_DrawRectSolid(bx + 14, by + 28, z + 0.01f, bw - 28, 1.0f, C2D_Color32(255, 255, 255, 40));

        /* Fields */
        float fy = by + 36.0f;
        float step = 22.0f;

        drawText("Titre :", bx + 16, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(140, 150, 170, 255));
        char titleTrunc[44];
        strncpy(titleTrunc, s_infoTitle, sizeof(titleTrunc) - 1);
        titleTrunc[sizeof(titleTrunc) - 1] = '\0';
        drawText(titleTrunc, bx + 80, fy, z + 0.01f, 0.40f, 0.40f, C2D_Color32(255, 255, 255, 255));
        fy += step;

        drawText("Editeur :", bx + 16, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(140, 150, 170, 255));
        drawText(s_infoPublisher, bx + 80, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(220, 225, 235, 255));
        fy += step;

        drawText("Type :", bx + 16, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(140, 150, 170, 255));
        drawText(s_infoType, bx + 80, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(100, 200, 255, 255));
        fy += step;

        drawText("Title ID :", bx + 16, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(140, 150, 170, 255));
        drawText(s_infoTid, bx + 80, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(255, 230, 130, 255));
        fy += step;

        drawText("Taille :", bx + 16, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(140, 150, 170, 255));
        drawText(s_infoSize, bx + 80, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(200, 205, 215, 255));
        fy += step;

        drawText("Chemin :", bx + 16, fy, z + 0.01f, 0.38f, 0.38f, C2D_Color32(140, 150, 170, 255));
        char pathTrunc[50];
        strncpy(pathTrunc, s_infoPath, sizeof(pathTrunc) - 1);
        pathTrunc[sizeof(pathTrunc) - 1] = '\0';
        drawText(pathTrunc, bx + 80, fy, z + 0.01f, 0.34f, 0.34f, C2D_Color32(170, 185, 200, 255));

        /* Footer */
        drawText("[B] Fermer", bx + bw * 0.5f - 24, by + bh - 18, z + 0.01f, 0.38f, 0.38f,
                 C2D_Color32(160, 170, 185, 220));
    }
}
