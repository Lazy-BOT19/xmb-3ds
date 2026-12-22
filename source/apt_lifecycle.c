/*
 * XMB3DS - apt_lifecycle.c
 * Robust Horizon OS / APT lifecycle management:
 * sleep mode, Home button interception, suspension/restoration hooks,
 * and guaranteed emergency exit (long Start).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <3ds.h>
#include "apt_lifecycle.h"
#include "xmb_config.h"

#define EMERGENCY_EXIT_TIME 2.0f

static aptHookCookie s_aptCookie;
static bool s_wasRestored       = false;
static bool s_interceptHome     = false;
static bool s_homePressed       = false;
static float s_startHoldTimer   = 0.0f;
static bool s_shouldQuitApp     = false;

/* ── APT Hook Callback ── */
static void aptLifecycleHook(APT_HookType hook, void *param)
{
    (void)param;
    switch (hook) {
        case APTHOOK_ONSUSPEND:
            /* Yielding GPU / saving state */
            break;

        case APTHOOK_ONRESTORE:
        case APTHOOK_ONWAKEUP:
            /* Console woken up or un-suspended: signal tick re-sync */
            s_wasRestored = true;
            s_startHoldTimer = 0.0f;
            break;

        case APTHOOK_ONSLEEP:
            /* System entering sleep mode */
            s_startHoldTimer = 0.0f;
            break;

        case APTHOOK_ONEXIT:
            s_shouldQuitApp = true;
            break;

        default:
            break;
    }
}

/* ── Public API ── */

void apt_lifecycle_init(void)
{
    s_wasRestored    = false;
    s_interceptHome  = false;
    s_homePressed    = false;
    s_startHoldTimer = 0.0f;
    s_shouldQuitApp  = false;

    /* Register APT status hook */
    aptHook(&s_aptCookie, aptLifecycleHook, NULL);

    /* Allow standard sleep mode */
    aptSetSleepAllowed(true);

    /* Default: Home allowed (not intercepted) */
    aptSetHomeAllowed(true);
}

void apt_lifecycle_exit(void)
{
    /* Always restore standard Home button policy on exit */
    aptSetHomeAllowed(true);

    /* Unregister hook */
    aptUnhook(&s_aptCookie);
}

bool apt_lifecycle_update(float dt, u32 kHeld)
{
    /* 1. Check if APT told us to close */
    if (aptShouldClose() || s_shouldQuitApp)
        return false;

    /* 2. Handle HOME button interception */
    if (s_interceptHome) {
        if (aptCheckHomePressRejected()) {
            s_homePressed = true;
        }
    } else {
        /* If HOME is allowed, let libctru process the jump */
        if (aptShouldJumpToHome()) {
            aptJumpToHomeMenu();
        }
    }

    /* 3. Emergency exit: holding START for 2.0s */
    if (kHeld & KEY_START) {
        s_startHoldTimer += dt;
        if (s_startHoldTimer >= EMERGENCY_EXIT_TIME) {
            /* Force exit */
            return false;
        }
    } else {
        s_startHoldTimer = 0.0f;
    }

    return true;
}

bool apt_lifecycle_wasRestored(void)
{
    bool val = s_wasRestored;
    s_wasRestored = false;
    return val;
}

void apt_lifecycle_setInterceptHome(bool intercept)
{
    s_interceptHome = intercept;
    /* When intercept is true, tell Horizon OS not to jump out on HOME */
    aptSetHomeAllowed(!intercept);
}

bool apt_lifecycle_isHomeIntercepted(void)
{
    return s_interceptHome;
}

bool apt_lifecycle_checkHomeTriggered(void)
{
    bool pressed = s_homePressed;
    s_homePressed = false;
    return pressed;
}

float apt_lifecycle_getEmergencyExitProgress(void)
{
    if (s_startHoldTimer <= 0.0f) return 0.0f;
    float p = s_startHoldTimer / EMERGENCY_EXIT_TIME;
    return (p > 1.0f) ? 1.0f : p;
}

void apt_lifecycle_jumpToHomeMenu(void)
{
    if (envIsHomebrew()) {
        /* Under Homebrew Launcher / Rosalina */
        aptJumpToHomeMenu();
    } else {
        /* Under official Home Menu (CIA installation):
           Signaling exit cleanly returns to the Home Menu without jarring jump */
        s_shouldQuitApp = true;
    }
}

