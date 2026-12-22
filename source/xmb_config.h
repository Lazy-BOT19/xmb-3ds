/*
 * XMB3DS - xmb_config.h
 * Central configuration file: all design constants, layout coordinates,
 * timing parameters, color palettes, and memory budgets.
 */

#ifndef XMB_CONFIG_H
#define XMB_CONFIG_H

#include <3ds.h>
#include <citro2d.h>

/* ═══════════════════════════════════════════════════════════════════════════
 *  Display & Screen Geometry (Old 3DS & New 3DS)
 * ═══════════════════════════════════════════════════════════════════════════ */
#define SCREEN_TOP_WIDTH            400.0f
#define SCREEN_TOP_HEIGHT           240.0f
#define SCREEN_BOT_WIDTH            320.0f
#define SCREEN_BOT_HEIGHT           240.0f

/* ── XMB Categories (horizontal axis) ── */
typedef enum {
    CAT_SETTINGS = 0,
    CAT_CARTRIDGE,
    CAT_GAMES,
    CAT_SD,
    CAT_FAVORITES,
    CAT_COUNT
} XmbCategory;

/* ═══════════════════════════════════════════════════════════════════════════
 *  Layout: Category Horizontal Axis (Top Screen)
 *  Faithful PS3 XMB positioning: anchor at left third, scrolling horizontally
 * ═══════════════════════════════════════════════════════════════════════════ */
#define CAT_ACTIVE_X                110.0f
#define CAT_Y_POS                   46.0f
#define CAT_HORIZONTAL_SPACING      68.0f
#define CAT_ICON_SCALE_ACTIVE       0.95f
#define CAT_ICON_SCALE_INACTIVE     0.55f
#define CAT_ALPHA_ACTIVE            0xFF
#define CAT_ALPHA_INACTIVE          0x66

/* ═══════════════════════════════════════════════════════════════════════════
 *  Layout: Items Vertical Column (Top Screen)
 *  Selected item centered at Y=112 with open space below and continuous scaling
 * ═══════════════════════════════════════════════════════════════════════════ */
#define ITEM_ANCHOR_Y               112.0f
#define ITEM_SPACING_NORMAL         38.0f
#define ITEM_GAP_BELOW              18.0f
#define ITEM_ICON_BASE_SIZE         48.0f
#define ITEM_SCALE_FOCUSED          1.05f
#define ITEM_SCALE_NORMAL           0.65f
#define ITEM_LABEL_X_OFFSET         32.0f
#define ITEM_SUBTITLE_Y_OFFSET      16.0f

/* ═══════════════════════════════════════════════════════════════════════════
 *  Animation, Easing & Physics (Frame-rate independent)
 * ═══════════════════════════════════════════════════════════════════════════ */
#define TARGET_FRAMERATE            60.0f
#define ANIM_DECAY_RATE             12.0f   /* Exponential smoothing rate (1/s) */
#define ANIM_VELOCITY_DECAY         8.0f    /* Inertia velocity damping */
#define ANIM_SNAP_THRESHOLD         0.002f  /* Coordinate snap tolerance */

/* ═══════════════════════════════════════════════════════════════════════════
 *  Continuous Scrolling, Repeat & Circle Pad Joystick
 * ═══════════════════════════════════════════════════════════════════════════ */
#define REPEAT_INITIAL_DELAY        0.26f   /* Responsive hold delay before repeating starts */
#define REPEAT_INTERVAL_START       0.10f   /* Initial repeat speed (~10 items/s) */
#define REPEAT_INTERVAL_MIN         0.032f  /* Max accelerated repeat speed (~31 items/s) */
#define REPEAT_ACCEL_DURATION       0.85f   /* Quick acceleration to full speed */
#define CIRCLE_PAD_DEADZONE         40      /* Analog stick threshold (range -156..+156) */
#define CIRCLE_PAD_FAST_THRESHOLD   105     /* Tilt threshold for turbo acceleration */
#define INERTIA_DECAY_RATE          9.0f    /* Momentum decay on release */

/* ═══════════════════════════════════════════════════════════════════════════
 *  Stereoscopic 3D & Parallax Offsets
 *  (Pixels of horizontal shift per unit of 3D slider [0.0..1.0])
 * ═══════════════════════════════════════════════════════════════════════════ */
#define PARALLAX_WAVES             -2.2f    /* Deep behind screen plane */
#define PARALLAX_BASE               0.0f    /* Screen plane */
#define PARALLAX_ACTIVE_CAT         2.5f    /* Active category pops out */
#define PARALLAX_SELECTED_ITEM      4.5f    /* Focused item pops prominently */
#define PARALLAX_OVERLAY            6.0f    /* Floating toast / emergency bar */

/* ═══════════════════════════════════════════════════════════════════════════
 *  Dynamic Wave & Silky Ribbon Constants
 * ═══════════════════════════════════════════════════════════════════════════ */
#define WAVE_BASE_Y                 126.0f  /* Centerline anchor on top screen */
#define WAVE_SEGMENTS_HIGH          40      /* Segments along horizontal axis (High) */
#define WAVE_SEGMENTS_MED           30      /* Segments (Medium) */
#define WAVE_SEGMENTS_LOW           20      /* Segments (Low) */
#define WAVE_SPEED_SCALE            0.75f   /* Slow, hypnotic progression */

/* ═══════════════════════════════════════════════════════════════════════════
 *  Status & Notifications
 * ═══════════════════════════════════════════════════════════════════════════ */
#define STATUS_REFRESH_INTERVAL     1.0f
#define TOAST_DURATION              2.6f
#define TOAST_FADE_DURATION         0.5f

/* ═══════════════════════════════════════════════════════════════════════════
 *  Citro2D / Citro3D Memory Budgets (Old 3DS Safe)
 * ═══════════════════════════════════════════════════════════════════════════ */
#define C2D_OBJ_MAX                 2048
#define TEXT_BUFFER_SIZE            4096

/* ═══════════════════════════════════════════════════════════════════════════
 *  Titles & Dynamic Allocation
 * ═══════════════════════════════════════════════════════════════════════════ */
#define TITLES_INITIAL_CAPACITY     64
#define TITLES_GROWTH_STEP          64

/* ═══════════════════════════════════════════════════════════════════════════
 *  Security & Signatures
 * ═══════════════════════════════════════════════════════════════════════════ */
#define XMB_PAYLOAD_SIGNATURE       "CTR_XMB3DS_APP_V1"

/* File paths on SD */
#define PATH_BOOT_3DSX              "sdmc:/boot.3dsx"
#define PATH_BOOT_BACKUP_3DSX       "sdmc:/boot_hbmenu_orig.3dsx"
#define PATH_XMB_DEFAULT_3DSX       "sdmc:/3ds/XMB3DS/XMB3DS.3dsx"
#define PATH_LUMA_CONFIG            "sdmc:/luma/config.ini"
#define PATH_LUMA_CONFIG_BAK        "sdmc:/luma/config.ini.bak"
#define PATH_LUMA_CONFIG_TMP        "sdmc:/luma/config.ini.tmp"
#define PATH_FAVORITES              "sdmc:/3ds/XMB3DS/favorites.cfg"

/* ═══════════════════════════════════════════════════════════════════════════
 *  SD File Explorer & nds-bootstrap Paths
 * ═══════════════════════════════════════════════════════════════════════════ */
#define PATH_SD_ROOT                "sdmc:/"
#define PATH_SD_DEFAULT_EXPLORER    "sdmc:/"
#define PATH_NDS_BOOTSTRAP_INI      "sdmc:/_nds/nds-bootstrap.ini"
#define PATH_NDS_FORWARDER_DIR      "sdmc:/_nds/ntr-forwarder"
#define PATH_NDS_FORWARDER_TXT      "sdmc:/_nds/ntr-forwarder/path.txt"
#define SD_EXPLORER_MAX_FILES       512
#define FAVORITES_MAX_ITEMS         128

/* Standard Homebrew Launcher & TWL Bootstrap Title IDs */
#define TID_HBLDR_DEFAULT           0x000400000D921E00ULL /* Homebrew Launcher CIA */
#define TID_HBLDR_FALLBACK          0x0004001000021400ULL /* EUR Download Play */
#define TID_TWL_BOOTSTRAP_YANBF     0x0004800546574452ULL /* YANBF "FWTR" forwarder CIA */
#define TID_TWL_TWILIGHT_MENU       0x0004800453524C41ULL /* TWiLight Menu++ "SRLA" CIA */
#define TID_TWL_TWILIGHT_LAUNCHER   0x0004800553524C41ULL /* TWiLight Menu++ Game Launcher */

/* ═══════════════════════════════════════════════════════════════════════════
 *  Options Menu & Quick Settings
 * ═══════════════════════════════════════════════════════════════════════════ */
#define OPTIONS_MENU_WIDTH          145.0f
#define OPTIONS_MENU_ANIM_SPEED     14.0f
#define OPTIONS_ITEM_HEIGHT         24.0f
#define OPTIONS_MAX_ACTIONS         8

#endif /* XMB_CONFIG_H */
