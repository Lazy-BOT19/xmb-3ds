/*
 * XMB3DS - installer.h
 * Luma3DS autoboot installer / uninstaller with cache, security checks,
 * atomic config writes, and detailed UI status reporting.
 */

#ifndef INSTALLER_H
#define INSTALLER_H

#include <3ds.h>
#include <stdbool.h>

/* Status of autoboot feature */
typedef enum {
    AUTOBOOT_UNKNOWN,
    AUTOBOOT_ON,
    AUTOBOOT_OFF
} AutobootStatus;

/* Result code for installer operations */
typedef enum {
    INSTALL_OK = 0,
    INSTALL_ERR_SAME_FILE,
    INSTALL_ERR_SRC_MISSING,
    INSTALL_ERR_WRITE_FAILED,
    INSTALL_ERR_CONFIG_MISSING,
    INSTALL_ERR_CONFIG_PARSE,
    INSTALL_ERR_BACKUP_EXISTS,
    INSTALL_ERR_GENERIC
} InstallResult;

/* Initialise installer subsystem (stores argv[0]) */
void installer_init(const char *argv0);

/* Query current autoboot state (uses memory cache to avoid SD reads) */
AutobootStatus installer_getAutobootStatus(void);

/* Force cache invalidation so next query re-checks config */
void installer_invalidateCache(void);

/* Get last operation message (for Toast notification in UI) */
const char *installer_getLastMessage(void);

/* Enable XMB3DS autoboot:
   1. Check src != dst
   2. Backup boot.3dsx -> boot_hbmenu_orig.3dsx ONLY if not already XMB3DS
   3. Copy XMB3DS executable -> boot.3dsx
   4. Update autoboot_mode = 3ds in luma/config.ini atomically with .bak backup */
InstallResult installer_enableAutoboot(void);

/* Disable XMB3DS autoboot:
   1. Update autoboot_mode = off in luma/config.ini atomically
   2. Restore boot_hbmenu_orig.3dsx -> boot.3dsx (if backup exists) */
InstallResult installer_disableAutoboot(void);

/* Launch the official Nintendo Home Menu for the console's region */
void installer_launchHomeMenu(void);

/* Reboot the console */
void installer_reboot(void);

#endif /* INSTALLER_H */
