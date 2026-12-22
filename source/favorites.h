/**
 * XMB3DS - favorites.h
 * Unified persistent favorites system for Nintendo 3DS.
 * Supports installed 3DS titles, SD 3DSX executables, and SD NDS roms.
 * Saved to sdmc:/3ds/XMB3DS/favorites.cfg.
 */

#ifndef FAVORITES_H
#define FAVORITES_H

#include <3ds.h>
#include <citro2d.h>
#include <stdbool.h>
#include "xmb_config.h"

typedef enum {
    FAV_3DS_INSTALLED = 0,
    FAV_SD_3DSX,
    FAV_SD_NDS
} FavItemType;

typedef struct {
    FavItemType type;
    char name[128];
    char subname[128];
    char path[256];        /* SD path for 3DSX/NDS */
    u64 titleId;           /* Title ID for installed 3DS */
    FS_MediaType mediaType;/* Media type for installed 3DS */

    /* Cached icon */
    bool hasIcon;
    C2D_Image iconImage;
    C3D_Tex *iconTex;
    Tex3DS_SubTexture *iconSubTex;
} FavoriteItem;

/**
 * Initialise favorites from sdmc:/3ds/XMB3DS/favorites.cfg.
 */
void favorites_init(void);

/**
 * Free allocated textures and memory.
 */
void favorites_exit(void);

/**
 * Save favorites to config file atomically.
 */
bool favorites_save(void);

/**
 * Number of favorites.
 */
int favorites_getCount(void);

/**
 * Get favorite by index (NULL if out of bounds).
 */
FavoriteItem *favorites_get(int index);

/**
 * Check if an installed 3DS title is in favorites.
 */
bool favorites_hasInstalled(u64 titleId);

/**
 * Check if an SD path is in favorites.
 */
bool favorites_hasPath(const char *path);

/**
 * Add an installed 3DS title to favorites.
 */
bool favorites_addInstalled(u64 titleId, FS_MediaType media, const char *name, const char *subname);

/**
 * Add an SD file (.3dsx or .nds) to favorites.
 */
bool favorites_addSdFile(FavItemType type, const char *path, const char *name, const char *subname);

/**
 * Remove favorite at index.
 */
bool favorites_remove(int index);

/**
 * Remove favorite by installed titleId.
 */
bool favorites_removeInstalled(u64 titleId);

/**
 * Remove favorite by path.
 */
bool favorites_removePath(const char *path);

#endif /* FAVORITES_H */

