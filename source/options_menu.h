#ifndef OPTIONS_MENU_H
#define OPTIONS_MENU_H

#include <3ds.h>
#include <citro2d.h>
#include "titles.h"
#include "sd_explorer.h"
#include "favorites.h"
#include "xmb_config.h"

/* ═══════════════════════════════════════════════════════════════════════════
 *  Options Submenu & Quick Settings
 * ═══════════════════════════════════════════════════════════════════════════ */

typedef enum {
    OPT_ACTION_START = 0,
    OPT_ACTION_FAVORITE_TOGGLE,
    OPT_ACTION_INFO,
    OPT_ACTION_SORT_CHANGE,
    OPT_ACTION_BRIGHTNESS,
    OPT_ACTION_VOLUME,
    OPT_ACTION_WAVE_QUALITY,
    OPT_ACTION_3D_MODE,
    OPT_ACTION_CLOSE,
    OPT_ACTION_COUNT
} OptionActionId;

typedef struct {
    OptionActionId id;
    char           label[64];
    char           valueStr[32];
} OptionMenuItem;

typedef enum {
    MODE_3D_NORMAL = 0,
    MODE_3D_FORCE_2D,
    MODE_3D_INVERTED,
    MODE_3D_COUNT
} Mode3DSetting;

/* Lifecycle */
void options_menu_init(void);
void options_menu_free(void);

/* State */
bool options_menu_isOpen(void);
bool options_menu_isInfoModalOpen(void);
void options_menu_open(int curCat, int curItem);
void options_menu_close(void);

/* Input & Logic */
bool options_menu_handleInput(u32 kDown, u32 kHeld);
void options_menu_update(float dt);

/* Rendering */
void options_menu_render(C3D_RenderTarget *target, float slider, float eyeSign);

/* Quick Settings API */
int           quick_getBrightness(void);
void          quick_setBrightness(int level);
void          quick_cycleBrightness(void);
const char   *quick_getBrightnessName(void);

Mode3DSetting quick_get3DMode(void);
void          quick_set3DMode(Mode3DSetting mode);
void          quick_cycle3DMode(void);
const char   *quick_get3DModeName(void);

#endif /* OPTIONS_MENU_H */
