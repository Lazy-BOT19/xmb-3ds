/*
 * XMB3DS - titles.c
 * Dynamic title enumeration (SD, Cartridge, NAND DSiWare), SMDH parsing,
 * icon GPU conversion, and favorites management.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include "titles.h"
#include "xmb_config.h"

/* ── Dynamic storage ── */
static TitleEntry  *s_titles        = NULL;
static int          s_titleCount    = 0;
static int          s_titleCapacity = 0;

static TitleEntry   s_cartridge;
static bool         s_hasCartridge  = false;

/* Favorites list */
static int         *s_favIndices    = NULL;
static int          s_favCount      = 0;
static int          s_favCapacity   = 0;

/* ── Helpers ── */

static bool ensureCapacity(int needed)
{
    if (needed <= s_titleCapacity)
        return true;

    int newCap = s_titleCapacity == 0 ? TITLES_INITIAL_CAPACITY : s_titleCapacity * 2;
    if (newCap < needed) newCap = needed;

    TitleEntry *newBuf = (TitleEntry *)realloc(s_titles, newCap * sizeof(TitleEntry));
    if (!newBuf) return false;

    s_titles = newBuf;
    s_titleCapacity = newCap;
    return true;
}

static bool ensureFavCapacity(int needed)
{
    if (needed <= s_favCapacity)
        return true;

    int newCap = s_favCapacity == 0 ? 32 : s_favCapacity * 2;
    if (newCap < needed) newCap = needed;

    int *newBuf = (int *)realloc(s_favIndices, newCap * sizeof(int));
    if (!newBuf) return false;

    s_favIndices = newBuf;
    s_favCapacity = newCap;
    return true;
}

static u8 getSystemLanguage(void)
{
    u8 lang = CFG_LANGUAGE_FR;
    if (R_FAILED(CFGU_GetSystemLanguage(&lang))) {
        lang = CFG_LANGUAGE_EN;
    }
    return lang;
}

/* Convert UTF-16LE to UTF-8 */
static void utf16ToUtf8(char *dst, size_t dstLen, const u16 *src, size_t srcCodeUnits)
{
    (void)srcCodeUnits;
    if (!dst || dstLen == 0) return;
    if (!src || src[0] == 0) {
        dst[0] = '\0';
        return;
    }
    ssize_t units = utf16_to_utf8((u8 *)dst, src, dstLen - 1);
    if (units < 0) units = 0;
    dst[units] = '\0';
}

/* ── SMDH loading via FSUSER_OpenFileDirectly ── */

bool loadTitleSMDH(u64 titleId, FS_MediaType mediaType, SMDH_struct *smdh)
{
    if (!smdh) return false;

    static const u32 filePathData[5] = {
        0x00000000, 0x00000000, 0x00000002, 0x6E6F6369, 0x00000000
    };

    u32 archPathData[4] = {
        (u32)(titleId & 0xFFFFFFFF),
        (u32)(titleId >> 32),
        (u32)mediaType,
        0x00000000
    };

    FS_Path archPath = { PATH_BINARY, sizeof(archPathData), archPathData };
    FS_Path filePath = { PATH_BINARY, sizeof(filePathData), filePathData };

    Handle fileHandle;
    if (R_FAILED(FSUSER_OpenFileDirectly(&fileHandle,
            ARCHIVE_SAVEDATA_AND_CONTENT, archPath, filePath,
            FS_OPEN_READ, 0)))
        return false;

    u32 bytesRead = 0;
    Result res = FSFILE_Read(fileHandle, &bytesRead, 0, smdh, sizeof(SMDH_struct));
    FSFILE_Close(fileHandle);

    return R_SUCCEEDED(res) &&
           bytesRead == sizeof(SMDH_struct) &&
           smdh->magic == 0x48444D53;
}

/* ── Name / Publisher extraction ── */

void smdhGetName(const SMDH_struct *smdh, char *out, size_t outLen)
{
    if (!smdh || !out || outLen == 0) return;
    u8 lang = getSystemLanguage();
    const u16 *src = smdh->titles[lang].shortDescription;

    /* Fallback to English if string is empty */
    if (src[0] == 0 && lang != CFG_LANGUAGE_EN)
        src = smdh->titles[CFG_LANGUAGE_EN].shortDescription;

    utf16ToUtf8(out, outLen, src, 0x40);

    /* If still empty, try long description */
    if (out[0] == '\0') {
        src = smdh->titles[lang].longDescription;
        if (src[0] == 0 && lang != CFG_LANGUAGE_EN)
            src = smdh->titles[CFG_LANGUAGE_EN].longDescription;
        utf16ToUtf8(out, outLen, src, 0x80);
    }
}

void smdhGetPublisher(const SMDH_struct *smdh, char *out, size_t outLen)
{
    if (!smdh || !out || outLen == 0) return;
    u8 lang = getSystemLanguage();
    const u16 *src = smdh->titles[lang].publisher;
    if (src[0] == 0 && lang != CFG_LANGUAGE_EN)
        src = smdh->titles[CFG_LANGUAGE_EN].publisher;
    utf16ToUtf8(out, outLen, src, 0x40);
}

/* ── Icon conversion: 48x48 Morton-tiled RGB565 -> C2D_Image ── */

void smdhIconToC2DImage(const SMDH_struct *smdh, TitleEntry *entry)
{
    if (!smdh || !entry) return;

    entry->iconTex = (C3D_Tex *)malloc(sizeof(C3D_Tex));
    entry->iconSubTex = (Tex3DS_SubTexture *)malloc(sizeof(Tex3DS_SubTexture));
    if (!entry->iconTex || !entry->iconSubTex) {
        if (entry->iconTex) { free(entry->iconTex); entry->iconTex = NULL; }
        if (entry->iconSubTex) { free(entry->iconSubTex); entry->iconSubTex = NULL; }
        entry->hasIcon = false;
        return;
    }

    if (!C3D_TexInit(entry->iconTex, 64, 64, GPU_RGB565)) {
        free(entry->iconTex);
        free(entry->iconSubTex);
        entry->iconTex = NULL;
        entry->iconSubTex = NULL;
        entry->hasIcon = false;
        return;
    }

    C3D_TexSetFilter(entry->iconTex, GPU_LINEAR, GPU_LINEAR);
    memset(entry->iconTex->data, 0, 64 * 64 * sizeof(u16));

    /*
     * SMDH largeIcon: 48x48 pixels stored as 6x6 Morton tiles (8x8 = 64 pixels each).
     * Destination texture: 64x64 stored as 8x8 Morton tiles.
     * Copy tile row by tile row: 6 tiles of 64 u16 per source row.
     */
    u16       *dst = (u16 *)entry->iconTex->data;
    const u16 *src = smdh->largeIcon;

    for (int ty = 0; ty < 6; ty++) {
        memcpy(&dst[ty * 8 * 64], &src[ty * 6 * 64], 6 * 64 * sizeof(u16));
    }

    C3D_TexFlush(entry->iconTex);

    entry->iconSubTex->width  = 48;
    entry->iconSubTex->height = 48;
    entry->iconSubTex->left   = 0.0f;
    entry->iconSubTex->top    = 1.0f;
    entry->iconSubTex->right  = 48.0f / 64.0f;
    entry->iconSubTex->bottom = 1.0f - (48.0f / 64.0f);

    entry->iconImage.tex    = entry->iconTex;
    entry->iconImage.subtex = entry->iconSubTex;
    entry->hasIcon = true;
}

static void freeTitleEntry(TitleEntry *e)
{
    if (!e) return;
    if (e->iconTex) {
        C3D_TexDelete(e->iconTex);
        free(e->iconTex);
        e->iconTex = NULL;
    }
    if (e->iconSubTex) {
        free(e->iconSubTex);
        e->iconSubTex = NULL;
    }
    e->hasIcon = false;
}

/* ── Scan titles from a given media ── */

static void scanMedia(FS_MediaType media, TitleScanCallback progressCb, int *runningCount, int totalEstimate)
{
    u32 count = 0;
    Result resCount = AM_GetTitleCount(media, &count);
    if (R_FAILED(resCount) || count == 0) {
        if (media == MEDIATYPE_GAME_CARD) {
            bool inserted = false;
            if (R_SUCCEEDED(FSUSER_CardSlotIsInserted(&inserted)) && inserted) {
                FS_CardType cardType = CARD_CTR;
                FSUSER_GetCardType(&cardType);
                freeTitleEntry(&s_cartridge);
                memset(&s_cartridge, 0, sizeof(TitleEntry));
                s_cartridge.titleId   = (cardType == CARD_TWL) ? 0x00048005484E4841ULL : 0;
                s_cartridge.mediaType = MEDIATYPE_GAME_CARD;
                s_cartridge.isDSiWare = false;
                if (cardType == CARD_TWL) {
                    strncpy(s_cartridge.name, "Cartouche Nintendo DS", sizeof(s_cartridge.name));
                    strncpy(s_cartridge.publisher, "Nintendo DS Slot-1", sizeof(s_cartridge.publisher));
                } else {
                    strncpy(s_cartridge.name, "Cartouche 3DS (CTR)", sizeof(s_cartridge.name));
                    strncpy(s_cartridge.publisher, "Nintendo 3DS", sizeof(s_cartridge.publisher));
                }
                s_cartridge.hasIcon = false;
                s_hasCartridge = true;
            }
        }
        return;
    }

    u64 *ids = (u64 *)malloc(count * sizeof(u64));
    if (!ids) return;

    u32 readCount = 0;
    if (R_FAILED(AM_GetTitleList(&readCount, media, count, ids))) {
        free(ids);
        return;
    }

    SMDH_struct *smdh = (SMDH_struct *)malloc(sizeof(SMDH_struct));
    if (!smdh) { free(ids); return; }

    for (u32 i = 0; i < readCount; i++) {
        u64 tid = ids[i];
        u32 highId = (u32)(tid >> 32);

        bool isGame = false;
        bool isDSi  = false;

        if (media == MEDIATYPE_SD) {
            /* SD: Standard 3DS Applications (0x00040000) */
            if (highId == 0x00040000) isGame = true;
        } else if (media == MEDIATYPE_NAND) {
            /* NAND: DSiWare (0x00048004 system / 0x00048000 eShop) */
            if (highId == 0x00048004 || highId == 0x00048000) {
                isGame = true;
                isDSi  = true;
            }
        } else if (media == MEDIATYPE_GAME_CARD) {
            isGame = true;
        }

        if (!isGame) continue;
        if (tid == XMB3DS_TITLE_ID) continue;

        /* For game card: store in s_cartridge */
        if (media == MEDIATYPE_GAME_CARD) {
            freeTitleEntry(&s_cartridge);
            memset(&s_cartridge, 0, sizeof(TitleEntry));
            s_cartridge.titleId   = tid;
            s_cartridge.mediaType = MEDIATYPE_GAME_CARD;
            s_cartridge.isDSiWare = false;

            if (loadTitleSMDH(tid, media, smdh)) {
                smdhGetName(smdh, s_cartridge.name, sizeof(s_cartridge.name));
                smdhGetPublisher(smdh, s_cartridge.publisher, sizeof(s_cartridge.publisher));
                smdhIconToC2DImage(smdh, &s_cartridge);
            } else {
                snprintf(s_cartridge.name, sizeof(s_cartridge.name), "Cartouche CTR");
                s_cartridge.hasIcon = false;
            }
            s_hasCartridge = true;

            if (progressCb) {
                (*runningCount)++;
                progressCb(*runningCount, totalEstimate, s_cartridge.name);
            }
            continue;
        }

        /* Normal installed title (SD or NAND DSiWare) */
        if (!ensureCapacity(s_titleCount + 1))
            break;

        TitleEntry *e = &s_titles[s_titleCount];
        memset(e, 0, sizeof(TitleEntry));
        e->titleId   = tid;
        e->mediaType = media;
        e->isDSiWare = isDSi;

        if (loadTitleSMDH(tid, media, smdh)) {
            smdhGetName(smdh, e->name, sizeof(e->name));
            smdhGetPublisher(smdh, e->publisher, sizeof(e->publisher));
            smdhIconToC2DImage(smdh, e);
        } else {
            if (isDSi) {
                snprintf(e->name, sizeof(e->name), "DSiWare 0x%08lX", (unsigned long)(tid & 0xFFFFFFFF));
                snprintf(e->publisher, sizeof(e->publisher), "Nintendo DSi");
            } else {
                snprintf(e->name, sizeof(e->name), "Titre 0x%08lX", (unsigned long)(tid & 0xFFFFFFFF));
            }
            e->hasIcon = false;
        }

        s_titleCount++;

        if (progressCb) {
            (*runningCount)++;
            progressCb(*runningCount, totalEstimate, e->name);
        }
    }

    free(smdh);
    free(ids);
}

static int compareTitles(const void *a, const void *b)
{
    const TitleEntry *ta = (const TitleEntry *)a;
    const TitleEntry *tb = (const TitleEntry *)b;
    return strcasecmp(ta->name, tb->name);
}

/* ── Public API ── */

void titles_init(void)
{
    s_titles        = NULL;
    s_titleCount    = 0;
    s_titleCapacity = 0;
    s_favIndices    = NULL;
    s_favCount      = 0;
    s_favCapacity   = 0;
    memset(&s_cartridge, 0, sizeof(s_cartridge));
    s_hasCartridge  = false;
}

void titles_free(void)
{
    if (s_titles) {
        for (int i = 0; i < s_titleCount; i++) {
            freeTitleEntry(&s_titles[i]);
        }
        free(s_titles);
        s_titles = NULL;
    }
    s_titleCount = 0;
    s_titleCapacity = 0;

    freeTitleEntry(&s_cartridge);
    s_hasCartridge = false;

    if (s_favIndices) {
        free(s_favIndices);
        s_favIndices = NULL;
    }
    s_favCount = 0;
    s_favCapacity = 0;
}

void titles_refresh(TitleScanCallback progressCb)
{
    titles_free();

    /* Estimate total titles for progress indicator */
    u32 sdCount = 0, nandCount = 0, cardCount = 0;
    AM_GetTitleCount(MEDIATYPE_SD, &sdCount);
    AM_GetTitleCount(MEDIATYPE_NAND, &nandCount);
    AM_GetTitleCount(MEDIATYPE_GAME_CARD, &cardCount);
    int totalEstimate = (int)(sdCount + nandCount + cardCount);
    if (totalEstimate < 1) totalEstimate = 1;

    int runningCount = 0;

    /* 1. SD titles */
    scanMedia(MEDIATYPE_SD, progressCb, &runningCount, totalEstimate);

    /* 2. NAND DSiWare titles */
    scanMedia(MEDIATYPE_NAND, progressCb, &runningCount, totalEstimate);

    /* 3. Physical Game Card */
    scanMedia(MEDIATYPE_GAME_CARD, progressCb, &runningCount, totalEstimate);

    /* Sort SD & NAND titles alphabetically */
    if (s_titleCount > 1) {
        qsort(s_titles, s_titleCount, sizeof(TitleEntry), compareTitles);
    }

    /* Load favorites */
    titles_loadFavorites();
}

int titles_getCount(void)
{
    return s_titleCount;
}

TitleEntry *titles_getEntry(int idx)
{
    if (!s_titles || idx < 0 || idx >= s_titleCount) return NULL;
    return &s_titles[idx];
}

TitleEntry *titles_getCartridge(void)
{
    bool inserted = false;
    if (R_SUCCEEDED(FSUSER_CardSlotIsInserted(&inserted))) {
        if (!inserted && s_hasCartridge) {
            freeTitleEntry(&s_cartridge);
            s_hasCartridge = false;
        } else if (inserted && !s_hasCartridge) {
            int dummy = 0;
            scanMedia(MEDIATYPE_GAME_CARD, NULL, &dummy, 1);
        }
    }
    return s_hasCartridge ? &s_cartridge : NULL;
}

/* ── Favorites ── */

void titles_loadFavorites(void)
{
    s_favCount = 0;

    FILE *f = fopen(PATH_FAVORITES, "r");
    if (!f) return;

    char line[64];
    while (fgets(line, sizeof(line), f)) {
        u64 fav = strtoull(line, NULL, 16);
        if (fav == 0) continue;

        for (int i = 0; i < s_titleCount; i++) {
            if (s_titles[i].titleId == fav) {
                s_titles[i].isFavorite = true;
                if (ensureFavCapacity(s_favCount + 1)) {
                    s_favIndices[s_favCount++] = i;
                }
                break;
            }
        }
    }
    fclose(f);
}

void titles_saveFavorites(void)
{
    mkdir("sdmc:/3ds", 0755);
    mkdir("sdmc:/3ds/XMB3DS", 0755);

    FILE *f = fopen(PATH_FAVORITES, "w");
    if (!f) return;

    for (int i = 0; i < s_titleCount; i++) {
        if (s_titles[i].isFavorite) {
            fprintf(f, "%016llX\n", (unsigned long long)s_titles[i].titleId);
        }
    }
    fclose(f);
}

void titles_toggleFavorite(int idx)
{
    if (!s_titles || idx < 0 || idx >= s_titleCount) return;
    s_titles[idx].isFavorite = !s_titles[idx].isFavorite;

    /* Rebuild favorite indices */
    s_favCount = 0;
    for (int i = 0; i < s_titleCount; i++) {
        if (s_titles[i].isFavorite && ensureFavCapacity(s_favCount + 1)) {
            s_favIndices[s_favCount++] = i;
        }
    }

    titles_saveFavorites();
}

int titles_getFavoriteCount(void)
{
    return s_favCount;
}

int titles_getFavoriteIndex(int favIdx)
{
    if (!s_favIndices || favIdx < 0 || favIdx >= s_favCount) return -1;
    return s_favIndices[favIdx];
}
