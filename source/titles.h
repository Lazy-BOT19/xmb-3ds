/*
 * XMB3DS - titles.h
 * Dynamic title enumeration (SD, Cartridge, NAND DSiWare), SMDH parsing,
 * icon GPU conversion, and favorites management.
 */

#ifndef TITLES_H
#define TITLES_H

#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <stdbool.h>

#define XMB3DS_TITLE_ID  0x000400000F800100ULL
#define SMDH_SIZE        0x36C0

/* ── SMDH structure (ExeFS .icon) ── */
typedef struct {
    u32 magic;         /* 0x48444D53 = "SMDH" */
    u16 version;
    u16 reserved;
    struct {
        u16 shortDescription[0x40];
        u16 longDescription[0x80];
        u16 publisher[0x40];
    } titles[16];
    u8  ratings[0x10];
    u32 region;
    u32 matchMakerId;
    u64 matchMakerBitId;
    u32 flags;
    u16 eulaVersion;
    u16 reserved2;
    u32 optimalBannerFrame;
    u32 streetpassId;
    u64 reserved3;
    u16 smallIcon[0x240];   /* 24x24 RGB565 Morton */
    u16 largeIcon[0x900];   /* 48x48 RGB565 Morton */
} SMDH_struct;

/* ── Per-title runtime entry ── */
typedef struct {
    u64           titleId;
    FS_MediaType  mediaType;
    char          name[256];
    char          publisher[256];
    C3D_Tex      *iconTex;
    Tex3DS_SubTexture *iconSubTex;
    C2D_Image     iconImage;
    bool          hasIcon;
    bool          isFavorite;
    bool          isDSiWare;
} TitleEntry;

/* Progress callback during scanning */
typedef void (*TitleScanCallback)(int current, int total, const char *titleName);

/* ── Public API ── */
void  titles_init(void);
void  titles_free(void);
void  titles_refresh(TitleScanCallback progressCb); /* re-scan SD, NAND DSiWare, cartridge */
int   titles_getCount(void);
TitleEntry *titles_getEntry(int idx);
TitleEntry *titles_getCartridge(void); /* NULL if no cartridge inserted */

/* Favorites management */
void  titles_loadFavorites(void);
void  titles_saveFavorites(void);
void  titles_toggleFavorite(int idx);
int   titles_getFavoriteCount(void);
int   titles_getFavoriteIndex(int favIdx); /* maps fav slot -> global idx */

/* SMDH helpers */
bool  loadTitleSMDH(u64 titleId, FS_MediaType mediaType, SMDH_struct *smdh);
void  smdhIconToC2DImage(const SMDH_struct *smdh, TitleEntry *entry);
void  smdhGetName(const SMDH_struct *smdh, char *out, size_t outLen);
void  smdhGetPublisher(const SMDH_struct *smdh, char *out, size_t outLen);

#endif /* TITLES_H */
