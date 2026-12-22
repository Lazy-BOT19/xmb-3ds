/**
 * XMB3DS - sd_explorer.c
 * Integrated SD card directory browser, SMDH/3DSX metadata extraction,
 * NDS ROM banner/icon extraction, sorting, and direct execution via
 * hb:ldr and nds-bootstrap.
 */

#include "sd_explorer.h"
#include "titles.h"
#include "audio.h"
#include "xmb_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

static SdFileEntry *s_entries = NULL;
static int s_entryCount = 0;
static int s_entryCap = 0;
static char s_currentPath[256] = PATH_SD_DEFAULT_EXPLORER;
static SdSortMode s_sortMode = SORT_TYPE;

static const char *s_sortNames[SORT_COUNT] = {
    "Nom (A-Z)",
    "Nom (Z-A)",
    "Type",
    "Date"
};

/* Safe string copy with guaranteed null-termination */
static inline void safeCopy(char *dst, const char *src, size_t maxLen) {
    if (!dst || maxLen == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t l = strlen(src);
    if (l >= maxLen) l = maxLen - 1;
    memcpy(dst, src, l);
    dst[l] = '\0';
}

/* Morton swizzling helper for 8x8 PICA200 GPU tiles */
static inline u32 morton8x8(u32 x, u32 y) {
    return (x & 1) | ((y & 1) << 1) |
           ((x & 2) << 1) | ((y & 2) << 2) |
           ((x & 4) << 2) | ((y & 4) << 3);
}

static void freeEntryIcon(SdFileEntry *e) {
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

static void clearEntries(void) {
    if (s_entries) {
        for (int i = 0; i < s_entryCount; i++) {
            freeEntryIcon(&s_entries[i]);
        }
        free(s_entries);
        s_entries = NULL;
    }
    s_entryCount = 0;
    s_entryCap = 0;
}

static bool ensureCapacity(int needed) {
    if (needed <= s_entryCap) return true;
    int newCap = s_entryCap == 0 ? 32 : s_entryCap * 2;
    if (newCap < needed) newCap = needed;
    SdFileEntry *nb = (SdFileEntry *)realloc(s_entries, newCap * sizeof(SdFileEntry));
    if (!nb) return false;
    s_entries = nb;
    s_entryCap = newCap;
    return true;
}

/* Decode 32x32 4bpp NDS tile icon into a 64x64 GPU_RGBA8 Morton texture */
static bool decodeNdsIcon(const u8 *tileData, const u16 *palette, SdFileEntry *entry) {
    if (!tileData || !palette || !entry) return false;

    entry->iconTex = (C3D_Tex *)malloc(sizeof(C3D_Tex));
    entry->iconSubTex = (Tex3DS_SubTexture *)malloc(sizeof(Tex3DS_SubTexture));
    if (!entry->iconTex || !entry->iconSubTex) {
        if (entry->iconTex) { free(entry->iconTex); entry->iconTex = NULL; }
        if (entry->iconSubTex) { free(entry->iconSubTex); entry->iconSubTex = NULL; }
        return false;
    }

    if (!C3D_TexInit(entry->iconTex, 64, 64, GPU_RGBA8)) {
        free(entry->iconTex);
        free(entry->iconSubTex);
        entry->iconTex = NULL;
        entry->iconSubTex = NULL;
        return false;
    }

    C3D_TexSetFilter(entry->iconTex, GPU_LINEAR, GPU_LINEAR);
    u32 *dst = (u32 *)entry->iconTex->data;
    memset(dst, 0, 64 * 64 * sizeof(u32));

    /*
     * NDS icon: 32x32 pixels in 4x4 tiles of 8x8 pixels.
     * Each 8x8 tile = 32 bytes (8 rows of 4 bytes, 2 nibbles per byte).
     * Destination texture: 64x64 (8x8 tiles of 8x8 pixels).
     */
    for (int ty = 0; ty < 4; ty++) {
        for (int tx = 0; tx < 4; tx++) {
            const u8 *srcTile = &tileData[(ty * 4 + tx) * 32];
            u32 dstTileBase = (ty * 8 + tx) * 64;

            for (int py = 0; py < 8; py++) {
                for (int px = 0; px < 8; px++) {
                    int byteIdx = py * 4 + (px / 2);
                    u8 byteVal = srcTile[byteIdx];
                    u8 palIdx = (px & 1) ? ((byteVal >> 4) & 0x0F) : (byteVal & 0x0F);

                    u32 color = 0;
                    if (palIdx > 0 && palIdx < 16) {
                        u16 rawPal = palette[palIdx];
                        u32 r = ((rawPal & 0x1F) * 255) / 31;
                        u32 g = (((rawPal >> 5) & 0x1F) * 255) / 31;
                        u32 b = (((rawPal >> 10) & 0x1F) * 255) / 31;
                        u32 a = 255;
                        /* PICA200 GPU_RGBA8 little-endian layout: [A, B, G, R] */
                        color = (r << 24) | (g << 16) | (b << 8) | a;
                    }

                    u32 morton = morton8x8(px, py);
                    dst[dstTileBase + morton] = color;
                }
            }
        }
    }

    C3D_TexFlush(entry->iconTex);

    entry->iconSubTex->width  = 32;
    entry->iconSubTex->height = 32;
    entry->iconSubTex->left   = 0.0f;
    entry->iconSubTex->top    = 1.0f;
    entry->iconSubTex->right  = 32.0f / 64.0f;
    entry->iconSubTex->bottom = 1.0f - (32.0f / 64.0f);

    entry->iconImage.tex    = entry->iconTex;
    entry->iconImage.subtex = entry->iconSubTex;
    entry->hasIcon = true;
    return true;
}

/* Extract title & icon from .nds file */
static void parseNdsFile(const char *path, SdFileEntry *entry) {
    FILE *f = fopen(path, "rb");
    if (!f) return;

    char titleRaw[13] = {0};
    char codeRaw[5] = {0};
    fread(titleRaw, 1, 12, f);
    fseek(f, 0x0C, SEEK_SET);
    fread(codeRaw, 1, 4, f);

    /* Clean title string */
    for (int i = 11; i >= 0 && (titleRaw[i] == ' ' || titleRaw[i] == 0); i--) {
        titleRaw[i] = '\0';
    }
    if (titleRaw[0] != '\0') {
        safeCopy(entry->name, titleRaw, sizeof(entry->name));
    }
    if (codeRaw[0] != '\0') {
        snprintf(entry->subname, sizeof(entry->subname), "Nintendo DS [%s]", codeRaw);
    } else {
        safeCopy(entry->subname, "Jeu Nintendo DS", sizeof(entry->subname));
    }

    /* Banner offset at 0x68 */
    fseek(f, 0x68, SEEK_SET);
    u32 bannerOffset = 0;
    if (fread(&bannerOffset, 4, 1, f) == 1 && bannerOffset > 0) {
        fseek(f, bannerOffset, SEEK_SET);
        u16 version = 0;
        if (fread(&version, 2, 1, f) == 1 && version != 0) {
            u8 tileData[512];
            u16 palette[16];
            fseek(f, bannerOffset + 0x20, SEEK_SET);
            fread(tileData, 1, 512, f);
            fseek(f, bannerOffset + 0x220, SEEK_SET);
            fread(palette, 2, 16, f);

            decodeNdsIcon(tileData, palette, entry);

            /* Title strings: French at 0x440, English at 0x340 */
            u16 rawTitleUtf16[128];
            fseek(f, bannerOffset + 0x440, SEEK_SET); /* Try French */
            if (fread(rawTitleUtf16, 2, 128, f) == 128 && rawTitleUtf16[0] != 0) {
                char utf8Buf[256] = {0};
                ssize_t u = utf16_to_utf8((u8 *)utf8Buf, rawTitleUtf16, sizeof(utf8Buf) - 1);
                if (u > 0) {
                    char *nl = strchr(utf8Buf, '\n');
                    if (nl) {
                        *nl = '\0';
                        char *sub = nl + 1;
                        while (*sub == '\n' || *sub == '\r') sub++;
                        char *nl2 = strchr(sub, '\n');
                        if (nl2) *nl2 = '\0';
                        if (sub[0] != '\0') {
                            snprintf(entry->subname, sizeof(entry->subname), "%s [%s]", sub, codeRaw);
                        }
                    }
                    if (utf8Buf[0] != '\0') {
                        safeCopy(entry->name, utf8Buf, sizeof(entry->name));
                    }
                }
            } else {
                /* English fallback */
                fseek(f, bannerOffset + 0x340, SEEK_SET);
                if (fread(rawTitleUtf16, 2, 128, f) == 128 && rawTitleUtf16[0] != 0) {
                    char utf8Buf[256] = {0};
                    ssize_t u = utf16_to_utf8((u8 *)utf8Buf, rawTitleUtf16, sizeof(utf8Buf) - 1);
                    if (u > 0) {
                        char *nl = strchr(utf8Buf, '\n');
                        if (nl) {
                            *nl = '\0';
                            char *sub = nl + 1;
                            while (*sub == '\n' || *sub == '\r') sub++;
                            char *nl2 = strchr(sub, '\n');
                            if (nl2) *nl2 = '\0';
                            if (sub[0] != '\0') {
                                snprintf(entry->subname, sizeof(entry->subname), "%s [%s]", sub, codeRaw);
                            }
                        }
                        if (utf8Buf[0] != '\0') {
                            safeCopy(entry->name, utf8Buf, sizeof(entry->name));
                        }
                    }
                }
            }
        }
    }

    fclose(f);
}

/* Extract title & icon from .3dsx file */
static void parse3dsxFile(const char *path, SdFileEntry *entry) {
    safeCopy(entry->subname, "Application 3DSX", sizeof(entry->subname));

    FILE *f = fopen(path, "rb");
    if (!f) return;

    struct {
        u32 magic;
        u16 headerSize;
        u16 relocHdrSize;
        u32 formatVer;
        u32 flags;
        u32 codeSegSize;
        u32 rodataSegSize;
        u32 dataSegSize;
        u32 bssSegSize;
    } hdr;

    if (fread(&hdr, 1, sizeof(hdr), f) != sizeof(hdr) || hdr.magic != 0x58534433) {
        fclose(f);
        return;
    }

    bool smdhFound = false;
    SMDH_struct smdh;

    if (hdr.headerSize >= 40) {
        struct {
            u32 smdhOffset;
            u32 smdhSize;
            u32 romfsOffset;
        } extHdr;
        if (fread(&extHdr, 1, sizeof(extHdr), f) == sizeof(extHdr)) {
            if (extHdr.smdhOffset > 0 && extHdr.smdhSize >= sizeof(SMDH_struct)) {
                fseek(f, extHdr.smdhOffset, SEEK_SET);
                if (fread(&smdh, 1, sizeof(SMDH_struct), f) == sizeof(SMDH_struct) &&
                    smdh.magic == 0x48444D53) {
                    smdhFound = true;
                }
            }
        }
    }
    fclose(f);

    /* Try adjacent .smdh if not embedded */
    if (!smdhFound) {
        char smdhPath[256];
        safeCopy(smdhPath, path, sizeof(smdhPath));
        char *ext = strrchr(smdhPath, '.');
        if (ext) {
            strcpy(ext, ".smdh");
            FILE *fsmdh = fopen(smdhPath, "rb");
            if (fsmdh) {
                if (fread(&smdh, 1, sizeof(SMDH_struct), fsmdh) == sizeof(SMDH_struct) &&
                    smdh.magic == 0x48444D53) {
                    smdhFound = true;
                }
                fclose(fsmdh);
            }
        }
    }

    if (smdhFound) {
        char name[128] = {0};
        char pub[128] = {0};
        smdhGetName(&smdh, name, sizeof(name));
        smdhGetPublisher(&smdh, pub, sizeof(pub));

        if (name[0] != '\0') safeCopy(entry->name, name, sizeof(entry->name));
        if (pub[0] != '\0') safeCopy(entry->subname, pub, sizeof(entry->subname));

        TitleEntry dummy;
        memset(&dummy, 0, sizeof(dummy));
        smdhIconToC2DImage(&smdh, &dummy);
        if (dummy.hasIcon) {
            entry->iconTex = dummy.iconTex;
            entry->iconSubTex = dummy.iconSubTex;
            entry->iconImage = dummy.iconImage;
            entry->hasIcon = true;
        }
    }
}

static int compareEntries(const void *a, const void *b) {
    const SdFileEntry *ea = (const SdFileEntry *)a;
    const SdFileEntry *eb = (const SdFileEntry *)b;

    /* ".." is always absolute first */
    if (strcmp(ea->relName, "..") == 0) return -1;
    if (strcmp(eb->relName, "..") == 0) return 1;

    /* Directories always before files */
    if (ea->type == SD_ENTRY_DIR && eb->type != SD_ENTRY_DIR) return -1;
    if (ea->type != SD_ENTRY_DIR && eb->type == SD_ENTRY_DIR) return 1;

    switch (s_sortMode) {
        case SORT_NAME_DESC:
            return strcasecmp(eb->name, ea->name);
        case SORT_TYPE:
            if (ea->type != eb->type) return (int)ea->type - (int)eb->type;
            return strcasecmp(ea->name, eb->name);
        case SORT_DATE:
            if (ea->mtime != eb->mtime) return (eb->mtime > ea->mtime) ? 1 : -1;
            return strcasecmp(ea->name, eb->name);
        case SORT_NAME_ASC:
        default:
            return strcasecmp(ea->name, eb->name);
    }
}

void sd_explorer_init(void) {
    safeCopy(s_currentPath, PATH_SD_DEFAULT_EXPLORER, sizeof(s_currentPath));
    sd_explorer_refresh();
}

void sd_explorer_exit(void) {
    clearEntries();
}

bool sd_explorer_cd(const char *path) {
    if (!path || path[0] == '\0') return false;

    if (strcmp(path, "..") == 0) {
        return sd_explorer_up();
    }

    char target[384];
    if (strncmp(path, "sdmc:", 5) == 0) {
        safeCopy(target, path, sizeof(target));
    } else {
        if (strcmp(s_currentPath, "sdmc:/") == 0) {
            snprintf(target, sizeof(target), "sdmc:/%s", path);
        } else {
            snprintf(target, sizeof(target), "%s/%s", s_currentPath, path);
        }
    }

    struct stat st;
    if (stat(target, &st) != 0 || !S_ISDIR(st.st_mode)) {
        return false;
    }

    safeCopy(s_currentPath, target, sizeof(s_currentPath));
    sd_explorer_refresh();
    return true;
}

bool sd_explorer_up(void) {
    if (strcmp(s_currentPath, PATH_SD_ROOT) == 0 ||
        strcmp(s_currentPath, "sdmc:/") == 0 ||
        strcmp(s_currentPath, "sdmc:") == 0) {
        return false;
    }

    char *lastSlash = strrchr(s_currentPath, '/');
    if (!lastSlash || lastSlash <= s_currentPath + 5) {
        strcpy(s_currentPath, PATH_SD_ROOT);
    } else {
        *lastSlash = '\0';
    }

    sd_explorer_refresh();
    return true;
}

void sd_explorer_refresh(void) {
    clearEntries();

    DIR *dir = opendir(s_currentPath);
    if (!dir) {
        /* Fall back to root if path invalid */
        strcpy(s_currentPath, PATH_SD_ROOT);
        dir = opendir(s_currentPath);
        if (!dir) return;
    }

    /* Add ".." navigation if not in root */
    if (strcmp(s_currentPath, PATH_SD_ROOT) != 0 &&
        strcmp(s_currentPath, "sdmc:/") != 0 &&
        strcmp(s_currentPath, "sdmc:") != 0) {
        if (ensureCapacity(s_entryCount + 1)) {
            SdFileEntry *e = &s_entries[s_entryCount++];
            memset(e, 0, sizeof(*e));
            strcpy(e->relName, "..");
            strcpy(e->name, ".. [Dossier parent]");
            strcpy(e->subname, "Remonter au niveau superieur");
            strcpy(e->fullPath, "..");
            e->type = SD_ENTRY_DIR;
        }
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        if (ent->d_name[0] == '.') continue; /* Skip hidden and ._* AppleDouble */

        char full[384];
        if (strcmp(s_currentPath, "sdmc:/") == 0) {
            snprintf(full, sizeof(full), "sdmc:/%s", ent->d_name);
        } else {
            snprintf(full, sizeof(full), "%s/%s", s_currentPath, ent->d_name);
        }

        struct stat st;
        if (stat(full, &st) != 0) continue;

        SdEntryType type = SD_ENTRY_OTHER;
        if (S_ISDIR(st.st_mode)) {
            type = SD_ENTRY_DIR;
        } else {
            const char *ext = strrchr(ent->d_name, '.');
            if (ext) {
                if (strcasecmp(ext, ".3dsx") == 0) type = SD_ENTRY_3DSX;
                else if (strcasecmp(ext, ".nds") == 0) type = SD_ENTRY_NDS;
            }
        }

        /* Skip unrecognized non-executable files to keep UI clean */
        if (type == SD_ENTRY_OTHER) continue;

        if (!ensureCapacity(s_entryCount + 1)) break;
        SdFileEntry *e = &s_entries[s_entryCount++];
        memset(e, 0, sizeof(*e));
        safeCopy(e->relName, ent->d_name, sizeof(e->relName));
        safeCopy(e->fullPath, full, sizeof(e->fullPath));
        e->type = type;
        e->fileSize = (u64)st.st_size;
        e->mtime = (u32)st.st_mtime;

        /* Default fallback name */
        safeCopy(e->name, ent->d_name, sizeof(e->name));
        char *dot = strrchr(e->name, '.');
        if (dot && type != SD_ENTRY_DIR) *dot = '\0';

        if (type == SD_ENTRY_DIR) {
            strcpy(e->subname, "Dossier");
        }
    }

    closedir(dir);

    /* Count items requiring metadata / icon extraction */
    int parseTotal = 0;
    for (int i = 0; i < s_entryCount; i++) {
        if (s_entries[i].type == SD_ENTRY_3DSX || s_entries[i].type == SD_ENTRY_NDS) {
            parseTotal++;
        }
    }

    /* Second pass: Extract metadata with visual loading progress for large folders */
    if (parseTotal > 0) {
        int parsed = 0;
        for (int i = 0; i < s_entryCount; i++) {
            SdFileEntry *e = &s_entries[i];
            if (e->type == SD_ENTRY_3DSX) {
                parsed++;
                xmb_renderLoadingCustom("Explorateur SD", s_currentPath, parsed, parseTotal, e->relName);
                parse3dsxFile(e->fullPath, e);
            } else if (e->type == SD_ENTRY_NDS) {
                parsed++;
                xmb_renderLoadingCustom("Explorateur SD", s_currentPath, parsed, parseTotal, e->relName);
                parseNdsFile(e->fullPath, e);
            }
        }
    }

    /* Sort entries */
    if (s_entryCount > 1) {
        qsort(s_entries, s_entryCount, sizeof(SdFileEntry), compareEntries);
    }
}

const char *sd_explorer_getCurrentPath(void) {
    return s_currentPath;
}

int sd_explorer_getCount(void) {
    return s_entryCount;
}

SdFileEntry *sd_explorer_getEntry(int index) {
    if (index < 0 || index >= s_entryCount) return NULL;
    return &s_entries[index];
}

void sd_explorer_cycleSortMode(void) {
    s_sortMode = (SdSortMode)((s_sortMode + 1) % SORT_COUNT);
    if (s_entryCount > 1) {
        qsort(s_entries, s_entryCount, sizeof(SdFileEntry), compareEntries);
    }
}

const char *sd_explorer_getSortModeName(void) {
    return s_sortNames[s_sortMode];
}

Result sd_launch3dsx(const char *path) {
    if (!path) return -1;

    Handle hbldr;
    Result rc = svcConnectToPort(&hbldr, "hb:ldr");
    if (R_FAILED(rc)) {
        return rc;
    }

    const char *relPath = path;
    if (strncmp(relPath, "sdmc:/", 6) == 0) relPath += 5;

    u32 pathLen = strlen(relPath) + 1;
    u32 *cmdbuf = getThreadCommandBuffer();

    /* HBLDR_SetTarget (cmd 2) */
    cmdbuf[0] = IPC_MakeHeader(2, 0, 2);
    cmdbuf[1] = IPC_Desc_StaticBuffer(pathLen, 0);
    cmdbuf[2] = (u32)relPath;

    rc = svcSendSyncRequest(hbldr);
    if (R_SUCCEEDED(rc)) rc = cmdbuf[1];

    /* HBLDR_SetArgv (cmd 3) */
    if (R_SUCCEEDED(rc)) {
        char argvBuf[1024];
        memset(argvBuf, 0, sizeof(argvBuf));
        argvBuf[0] = 1;
        strcpy(&argvBuf[1], relPath);

        cmdbuf[0] = IPC_MakeHeader(3, 0, 2);
        cmdbuf[1] = IPC_Desc_StaticBuffer(sizeof(argvBuf), 1);
        cmdbuf[2] = (u32)argvBuf;

        Result rcArg = svcSendSyncRequest(hbldr);
        if (R_SUCCEEDED(rcArg)) rcArg = cmdbuf[1];
    }

    svcCloseHandle(hbldr);
    return rc;
}

static void appendToBuffer(char *buf, size_t *curLen, size_t maxCap, const char *str) {
    if (!buf || !curLen || !str) return;
    size_t slen = strlen(str);
    if (*curLen + slen + 1 >= maxCap) return;
    memcpy(buf + *curLen, str, slen);
    *curLen += slen;
    buf[*curLen] = '\0';
}

static void updateTwilightSettings(const char *sdRomPath, const char *sdFolder) {
    mkdir("sdmc:/_nds", 0777);
    mkdir("sdmc:/_nds/TWiLightMenu", 0777);

    const char *settingsPath = "sdmc:/_nds/TWiLightMenu/settings.ini";
    char *fileBuf = NULL;
    long fileSize = 0;

    FILE *f = fopen(settingsPath, "r");
    if (f) {
        fseek(f, 0, SEEK_END);
        fileSize = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (fileSize > 0 && fileSize < 65536) {
            fileBuf = (char *)malloc(fileSize + 1);
            if (fileBuf) {
                size_t readBytes = fread(fileBuf, 1, fileSize, f);
                fileBuf[readBytes] = '\0';
            }
        }
        fclose(f);
    }

    struct {
        const char *key;
        char val[256];
        bool found;
    } targetKeys[] = {
        { "AUTORUNGAME", "1", false },
        { "AUTORUN_LAST_ROM", "1", false },
        { "AUTORUN", "1", false },
        { "SHOWLOGO", "0", false },
        { "USE_BOOTSTRAP", "1", false },
        { "LAUNCH_TYPE", "1", false },
        { "SECONDARY_ROM_PATH", "", false },
        { "ROM_PATH", "", false },
        { "BOOT_ROM", "", false },
        { "LAST_RAN_ROM", "", false },
        { "ROM_FOLDER", "", false }
    };
    safeCopy(targetKeys[6].val, sdRomPath, sizeof(targetKeys[6].val));
    safeCopy(targetKeys[7].val, sdRomPath, sizeof(targetKeys[7].val));
    safeCopy(targetKeys[8].val, sdRomPath, sizeof(targetKeys[8].val));
    safeCopy(targetKeys[9].val, sdRomPath, sizeof(targetKeys[9].val));
    safeCopy(targetKeys[10].val, sdFolder, sizeof(targetKeys[10].val));

    size_t outCap = (fileBuf ? fileSize : 0) + 8192;
    char *outBuf = (char *)malloc(outCap);
    if (!outBuf) {
        if (fileBuf) free(fileBuf);
        return;
    }
    outBuf[0] = '\0';
    size_t outLen = 0;

    if (fileBuf) {
        char *line = fileBuf;
        while (*line) {
            char *next = strchr(line, '\n');
            if (next) *next = '\0';

            /* Strip trailing \r */
            size_t lineLen = strlen(line);
            if (lineLen > 0 && line[lineLen - 1] == '\r') {
                line[lineLen - 1] = '\0';
            }

            /* Check if line starts with any target key */
            bool matched = false;
            for (size_t k = 0; k < sizeof(targetKeys)/sizeof(targetKeys[0]); k++) {
                size_t klen = strlen(targetKeys[k].key);
                if (strncasecmp(line, targetKeys[k].key, klen) == 0 &&
                    (line[klen] == '=' || line[klen] == ' ' || line[klen] == '\t')) {
                    char newLine[384];
                    snprintf(newLine, sizeof(newLine), "%s = %s\n", targetKeys[k].key, targetKeys[k].val);
                    appendToBuffer(outBuf, &outLen, outCap, newLine);
                    targetKeys[k].found = true;
                    matched = true;
                    break;
                }
            }

            if (!matched) {
                appendToBuffer(outBuf, &outLen, outCap, line);
                appendToBuffer(outBuf, &outLen, outCap, "\n");
            }

            if (!next) break;
            line = next + 1;
        }
        free(fileBuf);
    }

    /* Append any keys not found in existing content */
    for (size_t k = 0; k < sizeof(targetKeys)/sizeof(targetKeys[0]); k++) {
        if (!targetKeys[k].found) {
            char appendLine[384];
            snprintf(appendLine, sizeof(appendLine), "%s = %s\n", targetKeys[k].key, targetKeys[k].val);
            appendToBuffer(outBuf, &outLen, outCap, appendLine);
        }
    }

    /* Ensure [SRLOADER] section exists with these keys */
    if (strstr(outBuf, "[SRLOADER]") == NULL) {
        appendToBuffer(outBuf, &outLen, outCap, "\n[SRLOADER]\n");
        for (size_t k = 0; k < sizeof(targetKeys)/sizeof(targetKeys[0]); k++) {
            char appendLine[384];
            snprintf(appendLine, sizeof(appendLine), "%s = %s\n", targetKeys[k].key, targetKeys[k].val);
            appendToBuffer(outBuf, &outLen, outCap, appendLine);
        }
    }

    /* Ensure [TWILIGHT-MENU] section exists with these keys */
    if (strstr(outBuf, "[TWILIGHT-MENU]") == NULL) {
        appendToBuffer(outBuf, &outLen, outCap, "\n[TWILIGHT-MENU]\n");
        for (size_t k = 0; k < sizeof(targetKeys)/sizeof(targetKeys[0]); k++) {
            char appendLine[384];
            snprintf(appendLine, sizeof(appendLine), "%s = %s\n", targetKeys[k].key, targetKeys[k].val);
            appendToBuffer(outBuf, &outLen, outCap, appendLine);
        }
    }

    /* Write updated settings to primary and secondary locations */
    const char *destPaths[] = {
        "sdmc:/_nds/TWiLightMenu/settings.ini",
        "sdmc:/_nds/settings.ini"
    };
    for (size_t i = 0; i < sizeof(destPaths)/sizeof(destPaths[0]); i++) {
        FILE *fout = fopen(destPaths[i], "w");
        if (fout) {
            fputs(outBuf, fout);
            fclose(fout);
        }
    }

    free(outBuf);
}

Result sd_launchNds(const char *path) {
    if (!path) return -1;

    /* Normalize to POSIX path without 'sdmc:' (e.g. '/NDS/game.nds') */
    const char *posixPath = path;
    if (strncmp(posixPath, "sdmc:/", 6) == 0) {
        posixPath += 5;
    } else if (strncmp(posixPath, "sdmc:", 5) == 0) {
        posixPath += 5;
    }

    char cleanPosix[384];
    if (posixPath[0] != '/') {
        snprintf(cleanPosix, sizeof(cleanPosix), "/%s", posixPath);
    } else {
        safeCopy(cleanPosix, posixPath, sizeof(cleanPosix));
    }

    /* Build FAT32 'sd:' paths for nds-bootstrap */
    char sdRomPath[512];
    snprintf(sdRomPath, sizeof(sdRomPath), "sd:%s", cleanPosix);

    /* Determine sdFolder */
    char sdFolder[512];
    safeCopy(sdFolder, "sd:", sizeof(sdFolder));
    char tempFolder[384];
    safeCopy(tempFolder, cleanPosix, sizeof(tempFolder));
    char *lastSlash = strrchr(tempFolder, '/');
    if (lastSlash && lastSlash != tempFolder) {
        *lastSlash = '\0';
        strcat(sdFolder, tempFolder);
    } else {
        strcat(sdFolder, "/");
    }

    /* Determine save file path */
    char savPath[600];
    snprintf(savPath, sizeof(savPath), "sd:%s", cleanPosix);
    char *dot = strrchr(savPath, '.');
    if (dot) strcpy(dot, ".sav");
    else strcat(savPath, ".sav");

    if (lastSlash && lastSlash != tempFolder) {
        const char *filename = cleanPosix + (lastSlash - tempFolder) + 1;
        char bareName[128];
        safeCopy(bareName, filename, sizeof(bareName));
        char *bdot = strrchr(bareName, '.');
        if (bdot) *bdot = '\0';

        char checkSavesPath[600];
        snprintf(checkSavesPath, sizeof(checkSavesPath), "sdmc:%s/saves/%s.sav", tempFolder, bareName);
        struct stat stSav;
        if (stat(checkSavesPath, &stSav) == 0) {
            snprintf(savPath, sizeof(savPath), "sd:%s/saves/%s.sav", tempFolder, bareName);
        }
    }

    /* Ensure standard directories exist */
    mkdir("sdmc:/_nds", 0777);
    mkdir("sdmc:/_nds/ntr-forwarder", 0777);
    mkdir("sdmc:/_nds/nds-bootstrap", 0777);
    mkdir("sdmc:/_nds/YANBF", 0777);
    mkdir("sdmc:/_nds/forwarder", 0777);
    mkdir("sdmc:/_nds/TWiLightMenu", 0777);

    /* Remove stale soft-reset / autoboot cache files */
    remove("sdmc:/_nds/nds-bootstrap/softResetParams.bin");
    remove("sdmc:/_nds/softResetParams.bin");
    remove("sdmc:/_nds/TWiLightMenu/softResetParams.bin");

    /* 1. Update TWiLight Menu++ settings.ini to autorun this game */
    updateTwilightSettings(sdRomPath, sdFolder);

    /* 2. Write path.txt (POSIX path, NO trailing newline!) across standard forwarder dirs */
    const char *pathTxtLocations[] = {
        "sdmc:/_nds/ntr-forwarder/path.txt",
        "sdmc:/_nds/nds-bootstrap/path.txt",
        "sdmc:/_nds/YANBF/path.txt",
        "sdmc:/_nds/forwarder/path.txt",
        "sdmc:/_nds/TWiLightMenu/path.txt",
        "sdmc:/_nds/path.txt"
    };
    for (size_t i = 0; i < sizeof(pathTxtLocations) / sizeof(pathTxtLocations[0]); i++) {
        FILE *fpath = fopen(pathTxtLocations[i], "w");
        if (fpath) {
            fprintf(fpath, "%s", cleanPosix);
            fclose(fpath);
        }
    }

    /* 3. Write nds-bootstrap.ini (FAT sd: path) with standard DS NTR mode (DSI_MODE = 0) */
    const char *iniLocations[] = {
        "sdmc:/_nds/nds-bootstrap/nds-bootstrap.ini",
        "sdmc:/_nds/nds-bootstrap.ini",
        "sdmc:/_nds/TWiLightMenu/nds-bootstrap.ini"
    };
    for (size_t i = 0; i < sizeof(iniLocations) / sizeof(iniLocations[0]); i++) {
        FILE *fini = fopen(iniLocations[i], "w");
        if (fini) {
            fprintf(fini, "[NDS-BOOTSTRAP]\n");
            fprintf(fini, "NDS_PATH = %s\n", sdRomPath);
            fprintf(fini, "APP_PATH = %s\n", sdRomPath);
            fprintf(fini, "SAV_PATH = %s\n", savPath);
            fprintf(fini, "CONSOLE_MODEL = 2\n");
            fprintf(fini, "DSI_MODE = 0\n");
            fprintf(fini, "BOOST_CPU = 0\n");
            fprintf(fini, "BOOST_VRAM = 0\n");
            fprintf(fini, "LOGGING = 0\n");
            fprintf(fini, "RESET_SLOT1 = 0\n");
            fprintf(fini, "HOTKEY = 284\n");
            fprintf(fini, "QUIT_PATH = sd:/_nds/TWiLightMenu/main.srldr\n");
            fclose(fini);
        }
    }

    /* 4. Find installed TWiLight Menu++ / YANBF forwarder runner title */
    AM_TitleEntry info;
    u64 tidsToTry[] = {
        TID_TWL_TWILIGHT_LAUNCHER, /* 0x0004800553524C41ULL: TWiLight Menu++ Game Launcher (SD) */
        TID_TWL_TWILIGHT_MENU,     /* 0x0004800453524C41ULL: TWiLight Menu++ core (NAND) */
        TID_TWL_BOOTSTRAP_YANBF,   /* 0x0004800546574452ULL: YANBF "FWDR" (SD) */
        0x0004800446574452ULL,     /* YANBF "FWDR" (NAND) */
        0x00048005484E4441ULL,     /* DS Download Play runner (SD) */
        0x00048004484E4441ULL      /* DS Download Play runner (NAND) */
    };

    FS_MediaType targetMedia = MEDIATYPE_SD;
    u64 targetTid = 0;
    bool found = false;

    for (size_t i = 0; i < sizeof(tidsToTry) / sizeof(tidsToTry[0]); i++) {
        u64 tid = tidsToTry[i];
        if (R_SUCCEEDED(AM_GetTitleInfo(MEDIATYPE_SD, 1, &tid, &info))) {
            targetMedia = MEDIATYPE_SD;
            targetTid = tid;
            found = true;
            break;
        } else if (R_SUCCEEDED(AM_GetTitleInfo(MEDIATYPE_NAND, 1, &tid, &info))) {
            targetMedia = MEDIATYPE_NAND;
            targetTid = tid;
            found = true;
            break;
        }
    }

    if (found) {
        xmb_requestLaunch(targetTid, targetMedia);
        return 0;
    }

    return -1;
}
