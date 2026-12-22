/*
 * XMB3DS - xmb_ui.h
 * XMB (CrossMediaBar) UI rendering, navigation, continuous scrolling,
 * distance-based interpolation, stereoscopic 3D parallax, debug HUD,
 * GPU icons spritesheet, NDSP audio integration, and APT lifecycle.
 */

#ifndef XMB_UI_H
#define XMB_UI_H

#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <stdbool.h>
#include "titles.h"
#include "installer.h"
#include "apt_lifecycle.h"
#include "wave.h"
#include "audio.h"
#include "icons_sheet.h"
#include "sd_explorer.h"
#include "favorites.h"
#include "xmb_config.h"

/* ── Settings sub-items ── */
typedef enum {
    SET_AUTOBOOT_TOGGLE = 0,
    SET_HOME_INTERCEPT,
    SET_THEME_CHANGE,
    SET_WAVE_QUALITY,
    SET_SOUND_VOLUME,
    SET_BRIGHTNESS,
    SET_3D_MODE,
    SET_GOTO_HOME_MENU,
    SET_REBOOT,
    SET_COUNT
} SettingsItem;

/* ── Public API ── */
void xmb_triggerItemActivation(int cat, int item);
void xmb_showToast(const char *msg);

/* ── Lifecycle ── */
void xmb_init(void);
void xmb_free(void);

/* ── Per-frame update & render ── */
void xmb_handleInput(u32 kDown, u32 kHeld, touchPosition touch, circlePosition circlePos);
void xmb_update(float dt);
void xmb_renderTop(C3D_RenderTarget *target);
void xmb_renderTopEye(C3D_RenderTarget *target, float eyeSign, float slider);
void xmb_renderBottom(C3D_RenderTarget *target);

/* ── Loading Screen ── */
void xmb_setLoadingTargets(C3D_RenderTarget *top, C3D_RenderTarget *bot);
void xmb_renderLoading(C3D_RenderTarget *top, C3D_RenderTarget *bot,
                       int current, int total, const char *titleName);
void xmb_renderLoadingCustom(const char *header, const char *sub,
                            int current, int total, const char *itemName);

/* ── Toast notification system ── */
void xmb_showToast(const char *message);

/* ── Debug Overlay ── */
void xmb_toggleDebugOverlay(void);
bool xmb_isDebugOverlayVisible(void);

/* ── Query state ── */
void xmb_requestLaunch(u64 titleId, FS_MediaType mediaType);
bool xmb_shouldLaunchTitle(u64 *outTid, FS_MediaType *outMedia);
bool xmb_shouldQuit(void);

#endif /* XMB_UI_H */
