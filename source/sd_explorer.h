/**
 * XMB3DS - sd_explorer.h
 * Integrated SD card directory browser, SMDH/3DSX metadata extraction,
 * NDS ROM banner/icon extraction, sorting, and direct execution via
 * hb:ldr and nds-bootstrap.
 */

#ifndef SD_EXPLORER_H
#define SD_EXPLORER_H

#include <3ds.h>
#include <citro2d.h>
#include <stdbool.h>
#include "xmb_config.h"

typedef enum {
    SD_ENTRY_DIR = 0,
    SD_ENTRY_3DSX,
    SD_ENTRY_NDS,
    SD_ENTRY_OTHER
} SdEntryType;

typedef enum {
    SORT_NAME_ASC = 0,
    SORT_NAME_DESC,
    SORT_TYPE,
    SORT_DATE,
    SORT_COUNT
} SdSortMode;

typedef struct {
    char name[128];        /* Display name */
    char subname[128];     /* Subtitle / publisher / details */
    char fullPath[256];    /* Absolute path, e.g. "sdmc:/3ds/mario/app.3dsx" */
    char relName[128];     /* Bare filename/foldername */
    SdEntryType type;
    u64 fileSize;
    u32 mtime;

    /* Cached icon */
    bool hasIcon;
    C2D_Image iconImage;
    C3D_Tex *iconTex;
    Tex3DS_SubTexture *iconSubTex;
} SdFileEntry;

/**
 * Initialize SD explorer subsystem (starts in PATH_SD_DEFAULT_EXPLORER).
 */
void sd_explorer_init(void);

/**
 * Clean up explorer memory and textures.
 */
void sd_explorer_exit(void);

/**
 * Navigate into a directory path.
 */
bool sd_explorer_cd(const char *path);

/**
 * Navigate up one directory level (..).
 */
bool sd_explorer_up(void);

/**
 * Refresh current directory listing.
 */
void sd_explorer_refresh(void);

/**
 * Get current directory path.
 */
const char *sd_explorer_getCurrentPath(void);

/**
 * Number of entries in current directory.
 */
int sd_explorer_getCount(void);

/**
 * Get entry at index (NULL if out of bounds).
 */
SdFileEntry *sd_explorer_getEntry(int index);

/**
 * Cycle sorting mode.
 */
void sd_explorer_cycleSortMode(void);

/**
 * Get current sort mode name.
 */
const char *sd_explorer_getSortModeName(void);

/**
 * Launch a .3dsx file via hb:ldr / Luma Rosalina.
 */
Result sd_launch3dsx(const char *path);

/**
 * Launch a .nds file via nds-bootstrap / YANBF forwarder jump.
 */
Result sd_launchNds(const char *path);

#endif /* SD_EXPLORER_H */

