/*
 * XMB3DS - apt_lifecycle.h
 * Robust Horizon OS / APT lifecycle management:
 * sleep mode, Home button interception, suspension/restoration hooks,
 * and guaranteed emergency exit (long Start).
 */

#ifndef APT_LIFECYCLE_H
#define APT_LIFECYCLE_H

#include <3ds.h>
#include <stdbool.h>

/* ── Lifecycle Management API ── */
void apt_lifecycle_init(void);
void apt_lifecycle_exit(void);

/* Call at the start of each frame before reading HID input */
bool apt_lifecycle_update(float dt, u32 kHeld);

/* Query if app was just restored from sleep or suspension (resets flag) */
bool apt_lifecycle_wasRestored(void);

/* Home button interception policy */
void apt_lifecycle_setInterceptHome(bool intercept);
bool apt_lifecycle_isHomeIntercepted(void);

/* Check if HOME button was pressed while interception was active */
bool apt_lifecycle_checkHomeTriggered(void);

/* Progress of emergency exit (0.0f to 1.0f when holding START) */
float apt_lifecycle_getEmergencyExitProgress(void);

/* Cleanly jump to or return to the Nintendo Home Menu */
void apt_lifecycle_jumpToHomeMenu(void);

#endif /* APT_LIFECYCLE_H */

