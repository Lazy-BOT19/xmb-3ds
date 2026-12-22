/*
 * XMB3DS - main.c
 * Application entry point: initialisation, loading splash, main loop,
 * APT lifecycle integration, Circle Pad & D-pad input, stereoscopic 3D parallax,
 * title jump, and clean shutdown.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include "titles.h"
#include "xmb_ui.h"
#include "installer.h"
#include "apt_lifecycle.h"
#include "xmb_config.h"

static C3D_RenderTarget *s_topTargetLeft  = NULL;
static C3D_RenderTarget *s_topTargetRight = NULL;
static C3D_RenderTarget *s_botTarget      = NULL;

static void onTitleScanProgress(int current, int total, const char *titleName)
{
    if (s_topTargetLeft && s_botTarget) {
        xmb_renderLoading(s_topTargetLeft, s_botTarget, current, total, titleName);
    }
}

int main(int argc, char *argv[])
{
    /* ═══════════════════════════════════════════════════════════════════
     * 1. System service initialisation
     * ═══════════════════════════════════════════════════════════════════ */
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_OBJ_MAX);
    C2D_Prepare();

    amInit();
    fsInit();
    cfguInit();
    ptmuInit();
    gspLcdInit();
    romfsInit();

    /* Create screen targets (Stereoscopic Top Left/Right + Bottom) */
    s_topTargetLeft  = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    s_topTargetRight = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT);
    s_botTarget      = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    xmb_setLoadingTargets(s_topTargetLeft, s_botTarget);

    /* ═══════════════════════════════════════════════════════════════════
     * 2. Subsystem init & APT lifecycle
     * ═══════════════════════════════════════════════════════════════════ */
    apt_lifecycle_init();
    installer_init((argc > 0) ? argv[0] : NULL);
    xmb_init();
    titles_init();

    /* Render initial loading splash */
    xmb_renderLoading(s_topTargetLeft, s_botTarget, 0, 1, "Recherche des jeux...");

    /* Scan titles with visual progress updates */
    titles_refresh(onTitleScanProgress);

    /* ═══════════════════════════════════════════════════════════════════
     * 3. Main Loop
     * ═══════════════════════════════════════════════════════════════════ */
    u64 lastTick = svcGetSystemTick();

    while (aptMainLoop())
    {
        /* Check if system was just restored/woken up to avoid dt spike */
        if (apt_lifecycle_wasRestored()) {
            lastTick = svcGetSystemTick();
        }

        /* Timing: compute dt in seconds */
        u64 curTick = svcGetSystemTick();
        float dt = (float)(curTick - lastTick) / (float)SYSCLOCK_ARM11;
        if (dt > 0.1f) dt = 0.1f;
        lastTick = curTick;

        /* Scan user input (Buttons, Touch, and Analog Circle Pad) */
        hidScanInput();
        u32 kDown = hidKeysDown();
        u32 kHeld = hidKeysHeld();
        touchPosition touch;
        hidTouchRead(&touch);
        circlePosition circlePos;
        hidCircleRead(&circlePos);

        /* Update APT lifecycle (HOME interception, emergency exit) */
        if (!apt_lifecycle_update(dt, kHeld))
            break;

        /* Handle XMB UI navigation (Continuous scrolling & acceleration) */
        xmb_handleInput(kDown, kHeld, touch, circlePos);

        /* Exit request */
        if (xmb_shouldQuit())
            break;

        /* Launch title request */
        u64 launchTid;
        FS_MediaType launchMedia;
        if (xmb_shouldLaunchTitle(&launchTid, &launchMedia))
        {
            u8 param[0x300];
            u8 hmac[0x20];
            memset(param, 0, sizeof(param));
            memset(hmac,  0, sizeof(hmac));

            Result res = APT_PrepareToDoApplicationJump(0, launchTid, launchMedia);
            if (R_SUCCEEDED(res)) {
                APT_DoApplicationJump(param, sizeof(param), hmac);
                break;
            }
        }

        /* Update animations, easing and repeat timers */
        xmb_update(dt);

        /* Render frame (Stereoscopic 3D when slider engaged, else 2D single-pass) */
        float slider = osGet3DSliderState();
        if (slider > 0.005f) {
            gfxSet3D(true);
            C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
            xmb_renderTopEye(s_topTargetLeft,  -1.0f, slider);
            xmb_renderTopEye(s_topTargetRight,  1.0f, slider);
            xmb_renderBottom(s_botTarget);
            C3D_FrameEnd(0);
        } else {
            gfxSet3D(false);
            C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
            xmb_renderTopEye(s_topTargetLeft, 0.0f, 0.0f);
            xmb_renderBottom(s_botTarget);
            C3D_FrameEnd(0);
        }
    }

    /* ═══════════════════════════════════════════════════════════════════
     * 4. Clean Shutdown
     * ═══════════════════════════════════════════════════════════════════ */
    titles_free();
    xmb_free();
    apt_lifecycle_exit();

    romfsExit();
    gspLcdExit();
    ptmuExit();
    cfguExit();
    fsExit();
    amExit();

    C2D_Fini();
    C3D_Fini();
    gfxExit();

    return 0;
}
