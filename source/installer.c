/*
 * XMB3DS - installer.c
 * Luma3DS autoboot installer / uninstaller with cache, security checks,
 * atomic config writes, and detailed UI status reporting.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ctype.h>
#include <3ds.h>
#include "installer.h"
#include "apt_lifecycle.h"
#include "xmb_config.h"

/* Home Menu title IDs by region */
#define HOME_MENU_EUR  0x0004003000009802ULL
#define HOME_MENU_USA  0x0004003000008F02ULL
#define HOME_MENU_JPN  0x0004003000008202ULL

/* Embedded marker in binary */
static const char s_xmbMarker[] = XMB_PAYLOAD_SIGNATURE;

/* Cached state */
static char s_selfPath[512] = {0};
static AutobootStatus s_cachedStatus = AUTOBOOT_UNKNOWN;
static char s_lastMessage[128] = "Pret";

/* ── Helpers ── */

static void setStatusMessage(const char *msg)
{
    if (!msg) return;
    strncpy(s_lastMessage, msg, sizeof(s_lastMessage) - 1);
    s_lastMessage[sizeof(s_lastMessage) - 1] = '\0';
}

const char *installer_getLastMessage(void)
{
    return s_lastMessage;
}

void installer_invalidateCache(void)
{
    s_cachedStatus = AUTOBOOT_UNKNOWN;
}

static bool fileExists(const char *path)
{
    struct stat st;
    return (stat(path, &st) == 0 && S_ISREG(st.st_mode));
}

/*
 * Check whether two paths refer to the exact same file.
 * Compares device & inode via stat(), or lowercase normalized paths.
 */
static bool isSameFile(const char *pathA, const char *pathB)
{
    if (!pathA || !pathB) return false;

    /* Canonical string check (case-insensitive for FAT32 SD) */
    if (strcasecmp(pathA, pathB) == 0)
        return true;

    /* stat comparison if both files already exist */
    struct stat stA, stB;
    if (stat(pathA, &stA) == 0 && stat(pathB, &stB) == 0) {
        if (stA.st_dev == stB.st_dev && stA.st_ino == stB.st_ino)
            return true;
    }

    return false;
}

/*
 * Check whether a .3dsx file is XMB3DS itself by searching for our embedded signature.
 */
static bool isXmbBinary(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    /* Scan first 64 KB or so for the marker */
    char buf[4096];
    size_t markerLen = strlen(s_xmbMarker);
    size_t bytesRead;
    bool found = false;

    while ((bytesRead = fread(buf, 1, sizeof(buf), f)) > 0) {
        for (size_t i = 0; i + markerLen <= bytesRead; i++) {
            if (memcmp(buf + i, s_xmbMarker, markerLen) == 0) {
                found = true;
                break;
            }
        }
        if (found) break;
    }

    fclose(f);
    return found;
}

/*
 * Safe copy: refuses if src == dst, writes via temporary file and checks bytes.
 */
static bool safeCopyFile(const char *src, const char *dst)
{
    if (isSameFile(src, dst)) {
        setStatusMessage("Refuse: source et destination identiques");
        return false;
    }

    FILE *fin = fopen(src, "rb");
    if (!fin) {
        setStatusMessage("Fichier source introuvable");
        return false;
    }

    /* Temporary destination */
    char tmpDst[512];
    snprintf(tmpDst, sizeof(tmpDst), "%s.tmp", dst);

    FILE *fout = fopen(tmpDst, "wb");
    if (!fout) {
        fclose(fin);
        setStatusMessage("Impossible d'ecrire sur la SD (protegee ?)");
        return false;
    }

    u8 buf[8192];
    size_t n;
    bool ok = true;
    size_t totalCopied = 0;

    while ((n = fread(buf, 1, sizeof(buf), fin)) > 0) {
        if (fwrite(buf, 1, n, fout) != n) {
            ok = false;
            break;
        }
        totalCopied += n;
    }

    fclose(fin);
    fflush(fout);
    fclose(fout);

    if (!ok || totalCopied == 0) {
        remove(tmpDst);
        setStatusMessage("Erreur d'ecriture du fichier");
        return false;
    }

    /* Atomic replace */
    remove(dst);
    if (rename(tmpDst, dst) != 0) {
        /* Fallback if rename across systems fails */
        remove(dst);
        if (rename(tmpDst, dst) != 0) {
            setStatusMessage("Erreur lors du renommage du fichier");
            return false;
        }
    }

    return true;
}

/*
 * Parse and safely modify config.ini line by line with atomic tmp file.
 */
static bool updateLumaAutobootMode(const char *newMode)
{
    if (!fileExists(PATH_LUMA_CONFIG)) {
        setStatusMessage("luma/config.ini introuvable");
        return false;
    }

    /* Create backup before editing */
    safeCopyFile(PATH_LUMA_CONFIG, PATH_LUMA_CONFIG_BAK);

    FILE *fin = fopen(PATH_LUMA_CONFIG, "r");
    if (!fin) {
        setStatusMessage("Impossible de lire luma/config.ini");
        return false;
    }

    FILE *fout = fopen(PATH_LUMA_CONFIG_TMP, "w");
    if (!fout) {
        fclose(fin);
        setStatusMessage("Impossible d'ecrire config.ini.tmp");
        return false;
    }

    char line[512];
    bool keyReplaced = false;
    bool inGlobalSection = true;

    while (fgets(line, sizeof(line), fin)) {
        /* Strip trailing newline / CR */
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) {
            line[--len] = '\0';
        }

        /* Detect section change */
        char *trimmed = line;
        while (*trimmed && isspace((unsigned char)*trimmed)) trimmed++;

        if (*trimmed == '[') {
            inGlobalSection = false;
        }

        /* Check for autoboot_mode in global section */
        if (inGlobalSection && !keyReplaced) {
            if (strncmp(trimmed, "autoboot_mode", 13) == 0) {
                char *eq = strchr(trimmed, '=');
                if (eq) {
                    fprintf(fout, "autoboot_mode = %s\n", newMode);
                    keyReplaced = true;
                    continue;
                }
            }
        }

        /* Write line as-is */
        fprintf(fout, "%s\n", line);
    }

    /* If autoboot_mode key was not found, append it at the beginning of file */
    if (!keyReplaced) {
        fprintf(fout, "autoboot_mode = %s\n", newMode);
        keyReplaced = true;
    }

    fclose(fin);
    fflush(fout);
    fclose(fout);

    /* Atomic replace */
    remove(PATH_LUMA_CONFIG);
    if (rename(PATH_LUMA_CONFIG_TMP, PATH_LUMA_CONFIG) != 0) {
        setStatusMessage("Echec du remplacement de config.ini");
        return false;
    }

    return true;
}

/* ── Public API ── */

void installer_init(const char *argv0)
{
    (void)s_xmbMarker; /* Reference marker */
    if (argv0 && argv0[0])
        strncpy(s_selfPath, argv0, sizeof(s_selfPath) - 1);
    else
        strncpy(s_selfPath, PATH_XMB_DEFAULT_3DSX, sizeof(s_selfPath) - 1);
    s_selfPath[sizeof(s_selfPath) - 1] = '\0';

    installer_invalidateCache();
    setStatusMessage("Initialise");
}

AutobootStatus installer_getAutobootStatus(void)
{
    /* Use cached value if known to avoid disk I/O each frame */
    if (s_cachedStatus != AUTOBOOT_UNKNOWN)
        return s_cachedStatus;

    FILE *f = fopen(PATH_LUMA_CONFIG, "r");
    if (!f) {
        s_cachedStatus = AUTOBOOT_OFF;
        return s_cachedStatus;
    }

    char line[256];
    bool inGlobal = true;
    s_cachedStatus = AUTOBOOT_OFF;

    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '[') inGlobal = false;
        if (inGlobal && strncmp(p, "autoboot_mode", 13) == 0) {
            char *eq = strchr(p, '=');
            if (eq) {
                while (*(++eq) && isspace((unsigned char)*eq));
                if (strncmp(eq, "3ds", 3) == 0) {
                    s_cachedStatus = AUTOBOOT_ON;
                }
                break;
            }
        }
    }

    fclose(f);
    return s_cachedStatus;
}

InstallResult installer_enableAutoboot(void)
{
    installer_invalidateCache();

    /* 1. Locate the source binary to copy to boot.3dsx */
    const char *src = s_selfPath;
    if (!fileExists(src))
        src = PATH_XMB_DEFAULT_3DSX;
    if (!fileExists(src)) {
        setStatusMessage("XMB3DS.3dsx introuvable sur la SD");
        return INSTALL_ERR_SRC_MISSING;
    }

    /* 2. Check if running already from boot.3dsx */
    if (isSameFile(src, PATH_BOOT_3DSX)) {
        /* Already installed as boot.3dsx, just ensure config.ini has autoboot_mode = 3ds */
        if (!updateLumaAutobootMode("3ds")) {
            return INSTALL_ERR_CONFIG_PARSE;
        }
        installer_invalidateCache();
        setStatusMessage("Autoboot active (deja boot.3dsx)");
        return INSTALL_OK;
    }

    /* 3. Backup original boot.3dsx ONLY if not already XMB and backup does not exist */
    if (fileExists(PATH_BOOT_3DSX)) {
        if (!fileExists(PATH_BOOT_BACKUP_3DSX)) {
            if (!isXmbBinary(PATH_BOOT_3DSX)) {
                if (!safeCopyFile(PATH_BOOT_3DSX, PATH_BOOT_BACKUP_3DSX)) {
                    setStatusMessage("Echec sauvegarde boot_hbmenu_orig.3dsx");
                    return INSTALL_ERR_WRITE_FAILED;
                }
            }
        }
    }

    /* 4. Copy XMB binary -> boot.3dsx */
    if (!safeCopyFile(src, PATH_BOOT_3DSX)) {
        return INSTALL_ERR_WRITE_FAILED;
    }

    /* 5. Update Luma config */
    if (!updateLumaAutobootMode("3ds")) {
        return INSTALL_ERR_CONFIG_PARSE;
    }

    installer_invalidateCache();
    setStatusMessage("Autoboot XMB active avec succes !");
    return INSTALL_OK;
}

InstallResult installer_disableAutoboot(void)
{
    installer_invalidateCache();

    /* 1. Update Luma config: set autoboot_mode = off */
    if (!updateLumaAutobootMode("off")) {
        return INSTALL_ERR_CONFIG_PARSE;
    }

    /* 2. Restore original boot.3dsx if backup exists */
    if (fileExists(PATH_BOOT_BACKUP_3DSX)) {
        if (safeCopyFile(PATH_BOOT_BACKUP_3DSX, PATH_BOOT_3DSX)) {
            remove(PATH_BOOT_BACKUP_3DSX);
            setStatusMessage("Autoboot desactive & hbmenu restaure");
        } else {
            setStatusMessage("Autoboot desactive (echec restauration)");
        }
    } else {
        setStatusMessage("Autoboot desactive (mode off)");
    }

    installer_invalidateCache();
    return INSTALL_OK;
}

void installer_launchHomeMenu(void)
{
    apt_lifecycle_jumpToHomeMenu();
}

void installer_reboot(void)
{
    aptInit();
    APT_HardwareResetAsync();
}
