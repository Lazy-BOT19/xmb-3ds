#!/usr/bin/env python3
"""
scripts/generate_xmb_assets.py
Generate authentic PS3 XMB icons (PNG RGBA) and synthesized UI sound effects (PCM16 WAV),
compile the icons into Citro2D GPU spritesheet (.t3x) via tex3ds, and package assets into romfs.
"""

import os
import sys
import math
import struct
import zlib
import subprocess

# Directories
PROJECT_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS_ICONS_DIR  = os.path.join(PROJECT_ROOT, "assets", "icons")
ASSETS_SOUNDS_DIR = os.path.join(PROJECT_ROOT, "assets", "sounds")
ROMFS_GFX_DIR     = os.path.join(PROJECT_ROOT, "romfs", "gfx")
ROMFS_SOUNDS_DIR  = os.path.join(PROJECT_ROOT, "romfs", "sounds")
THEME_DIR         = os.path.join(PROJECT_ROOT, "theme", "default")
SOURCE_DIR        = os.path.join(PROJECT_ROOT, "source")

for d in [ASSETS_ICONS_DIR, ASSETS_SOUNDS_DIR, ROMFS_GFX_DIR, ROMFS_SOUNDS_DIR, THEME_DIR]:
    os.makedirs(d, exist_ok=True)

# ═════════════════════════════════════════════════════════════════════════════
#  PNG RGBA Writer with Supersampling Anti-Aliasing
# ═════════════════════════════════════════════════════════════════════════════

def write_rgba_png(path, width, height, draw_fn, supersample=2):
    sw = width * supersample
    sh = height * supersample

    # Render supersampled grid
    buf = []
    for sy in range(sh):
        row = []
        for sx in range(sw):
            row.append(draw_fn(sx / float(sw), sy / float(sh), sx, sy, sw, sh))
        buf.append(row)

    # Downsample (box filter)
    raw = bytearray()
    ss2 = float(supersample * supersample)
    for y in range(height):
        raw.append(0) # PNG filter type 0 (None)
        for x in range(width):
            r_acc, g_acc, b_acc, a_acc = 0.0, 0.0, 0.0, 0.0
            for dy in range(supersample):
                for dx in range(supersample):
                    r, g, b, a = buf[y * supersample + dy][x * supersample + dx]
                    # Alpha-premultiplied accumulation for clean anti-aliasing
                    a_norm = a / 255.0
                    r_acc += r * a_norm
                    g_acc += g * a_norm
                    b_acc += b * a_norm
                    a_acc += a
            avg_a = a_acc / ss2
            if avg_a > 0.001:
                final_r = min(255, max(0, int((r_acc / ss2) / (avg_a / 255.0))))
                final_g = min(255, max(0, int((g_acc / ss2) / (avg_a / 255.0))))
                final_b = min(255, max(0, int((b_acc / ss2) / (avg_a / 255.0))))
                final_a = min(255, max(0, int(avg_a)))
            else:
                final_r, final_g, final_b, final_a = 0, 0, 0, 0
            raw.extend([final_r, final_g, final_b, final_a])

    comp = zlib.compress(bytes(raw), 9)
    ihdr_data = struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0) # 8-bit RGBA
    ihdr = struct.pack('>I', len(ihdr_data)) + b'IHDR' + ihdr_data + struct.pack('>I', zlib.crc32(b'IHDR' + ihdr_data))
    idat = struct.pack('>I', len(comp)) + b'IDAT' + comp + struct.pack('>I', zlib.crc32(b'IDAT' + comp))
    iend = struct.pack('>I', 0) + b'IEND' + struct.pack('>I', zlib.crc32(b'IEND'))

    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + ihdr + idat + iend)

# ═════════════════════════════════════════════════════════════════════════════
#  Vector Drawing Routines for Category Icons (80x80)
# ═════════════════════════════════════════════════════════════════════════════

def draw_cat_settings(u, v, sx, sy, sw, sh):
    # PS3 Briefcase / Toolbox with handle and metallic latch
    # Center (0.5, 0.5)
    dx = abs(u - 0.5)
    dy = abs(v - 0.55)

    # Box body: 0.32 wide, 0.22 high, rounded corners r=0.04
    bx = max(0.0, dx - 0.30)
    by = max(0.0, dy - 0.18)
    in_box = (bx*bx + by*by) <= (0.04*0.04)

    # Inner groove line at v = 0.55
    in_groove = in_box and abs(v - 0.55) < 0.015

    # Center latch (small square at center)
    in_latch = in_box and (dx < 0.05 and abs(v - 0.55) < 0.04)

    # Top handle: arch from u in [0.38, 0.62], v in [0.22, 0.33]
    in_handle = False
    if 0.36 <= u <= 0.64 and 0.20 <= v <= 0.34:
        hdx = max(0.0, dx - 0.10)
        hdy = max(0.0, abs(v - 0.30) - 0.04)
        dist_outer = hdx*hdx + hdy*hdy
        hdx_in = max(0.0, dx - 0.07)
        hdy_in = max(0.0, abs(v - 0.30) - 0.02)
        dist_inner = hdx_in*hdx_in + hdy_in*hdy_in
        in_handle = (dist_outer <= 0.04*0.04) and (dist_inner > 0.02*0.02)

    if in_latch:
        return (255, 230, 160, 255)
    if in_groove:
        return (180, 190, 210, 200)
    if in_box or in_handle:
        # Subtle vertical luminance gradient
        lum = int(220 + 35 * (1.0 - v))
        return (lum, lum, min(255, lum + 15), 255)
    return (0, 0, 0, 0)

def draw_cat_cartridge(u, v, sx, sy, sw, sh):
    # Nintendo 3DS Cartridge shape
    dx = abs(u - 0.5)
    dy = abs(v - 0.52)

    # Card body: width 0.56, height 0.62
    bx = max(0.0, dx - 0.24)
    by = max(0.0, dy - 0.27)
    in_card = (bx*bx + by*by) <= (0.04*0.04)

    # 3DS Card upper right notch bevel (asymmetry characteristic of 3DS carts)
    if u > 0.68 and v < 0.34:
        in_card = False

    # Label window: width 0.40, height 0.34, center (0.5, 0.54)
    lx = abs(u - 0.5)
    ly = abs(v - 0.54)
    in_label = in_card and (lx < 0.18 and ly < 0.15)

    # Top grip ribbing lines
    in_ribs = in_card and (0.28 <= v <= 0.34) and (int(sx / (sw / 20)) % 2 == 0) and dx < 0.20

    if in_label:
        return (70, 120, 200, 240)
    if in_ribs:
        return (160, 170, 190, 255)
    if in_card:
        lum = int(225 + 30 * (1.0 - v))
        return (lum, lum, min(255, lum + 10), 255)
    return (0, 0, 0, 0)

def draw_cat_games(u, v, sx, sy, sw, sh):
    # PS3 DualShock Gamepad silhouette
    # Main body: rounded pill spanning horizontally
    dx = abs(u - 0.5)
    dy = abs(v - 0.48)
    bx = max(0.0, dx - 0.22)
    by = max(0.0, dy - 0.10)
    in_body = (bx*bx + by*by) <= (0.12*0.12)

    # Left & Right grips extending downwards
    in_left_grip  = False
    in_right_grip = False
    if v >= 0.48:
        # Left grip tilted
        lgx = (u - 0.26) * 0.9 + (v - 0.66) * 0.4
        lgy = -(u - 0.26) * 0.4 + (v - 0.66) * 0.9
        in_left_grip = (lgx*lgx / (0.09*0.09) + lgy*lgy / (0.15*0.15)) <= 1.0

        # Right grip tilted
        rgx = (u - 0.74) * 0.9 - (v - 0.66) * 0.4
        rgy = (u - 0.74) * 0.4 + (v - 0.66) * 0.9
        in_right_grip = (rgx*rgx / (0.09*0.09) + rgy*rgy / (0.15*0.15)) <= 1.0

    # D-Pad cross cutout on left (center 0.32, 0.48)
    dpad_x = abs(u - 0.32)
    dpad_y = abs(v - 0.48)
    in_dpad = (dpad_x < 0.05 and dpad_y < 0.016) or (dpad_x < 0.016 and dpad_y < 0.05)

    # 4 Action buttons cutout on right (center 0.68, 0.48)
    btn_x = abs(u - 0.68)
    btn_y = abs(v - 0.48)
    in_btns = ((abs(btn_x - 0.035) < 0.014 and abs(btn_y) < 0.014) or
               (abs(btn_x) < 0.014 and abs(btn_y - 0.035) < 0.014))

    # Dual analog thumbsticks
    in_sticks = ((u - 0.42)**2 + (v - 0.58)**2 < 0.055**2) or ((u - 0.58)**2 + (v - 0.58)**2 < 0.055**2)

    if (in_body or in_left_grip or in_right_grip or in_sticks):
        if in_dpad or in_btns:
            return (60, 70, 90, 220)
        lum = int(225 + 30 * (1.0 - v))
        return (lum, lum, min(255, lum + 15), 255)
    return (0, 0, 0, 0)

def draw_cat_sd(u, v, sx, sy, sw, sh):
    # SD Card silhouette
    # Main body: u in [0.22, 0.78], v in [0.18, 0.84]
    if not (0.22 <= u <= 0.78 and 0.18 <= v <= 0.84):
        return (0, 0, 0, 0)
    # Cut top right corner
    if u > 0.62 and v < 0.34 and ((u - 0.62) + (0.34 - v) > 0.16):
        return (0, 0, 0, 0)
    # Notch on left edge
    if u < 0.27 and (0.36 <= v <= 0.44):
        return (0, 0, 0, 0)
    # Top contact pins
    if 0.22 <= v <= 0.32:
        pin_x = int((u - 0.28) * 20)
        if 0 <= pin_x <= 8 and (pin_x % 2 == 0):
            return (255, 225, 120, 255) # Gold contacts
    lum = int(225 + 30 * (1.0 - v))
    return (lum, lum, min(255, lum + 15), 255)

def draw_cat_favorites(u, v, sx, sy, sw, sh):
    # 5-pointed PS3 star with soft rounded tips and subtle facet lighting
    cx, cy = 0.5, 0.52
    dx = u - cx
    dy = v - cy
    dist = math.sqrt(dx*dx + dy*dy)
    if dist < 0.001:
        return (255, 235, 120, 255)

    angle = math.atan2(dy, dx) + math.pi / 2.0
    if angle < 0: angle += 2.0 * math.pi

    # Five points modulation
    point_angle = (2.0 * math.pi) / 5.0
    rel_angle = (angle % point_angle) - (point_angle / 2.0)
    star_radius = 0.18 + 0.18 * math.cos(5.0 * angle)

    if dist <= star_radius:
        # Radial facet shading
        facet = math.sin(5.0 * angle)
        lum = int(230 + 25 * facet)
        return (min(255, lum + 20), min(255, lum + 5), 110, 255)
    return (0, 0, 0, 0)

# ═════════════════════════════════════════════════════════════════════════════
#  Vector Drawing Routines for Item Icons (64x64)
# ═════════════════════════════════════════════════════════════════════════════

def draw_item_autoboot(u, v, sx, sy, sw, sh):
    # Rocket power icon
    dx = abs(u - 0.5)
    dy = v - 0.48
    in_body = (dx < 0.12 and abs(dy) < 0.22)
    in_nose = (dy < -0.15) and (dx < 0.12 * (1.0 - ((-dy - 0.15) / 0.18)))
    in_fin = (v > 0.52) and (dx < 0.28) and ((dx - 0.10) < (v - 0.52) * 1.2)
    if in_body or in_nose or in_fin:
        lum = int(210 + 45 * (1.0 - v))
        return (lum, min(255, lum + 10), lum, 255)
    return (0, 0, 0, 0)

def draw_item_home(u, v, sx, sy, sw, sh):
    # House / Home roof and walls
    dx = abs(u - 0.5)
    in_walls = (dx < 0.22 and 0.45 <= v <= 0.72)
    in_roof = (v <= 0.45 and v >= 0.24) and (dx <= (0.45 - v) * 1.5)
    in_door = (dx < 0.08 and 0.55 <= v <= 0.72)
    if (in_walls or in_roof) and not in_door:
        lum = int(220 + 35 * (1.0 - v))
        return (lum, lum, min(255, lum + 20), 255)
    return (0, 0, 0, 0)

def draw_item_theme(u, v, sx, sy, sw, sh):
    # Painter's Palette with color wells
    dx = u - 0.5
    dy = v - 0.5
    dist = math.sqrt(dx*dx + dy*dy)
    in_palette = (dist <= 0.32) and not ((u - 0.62)**2 + (v - 0.60)**2 < 0.08**2)
    # Color dots
    dot1 = ((u - 0.35)**2 + (v - 0.35)**2 < 0.045**2)
    dot2 = ((u - 0.50)**2 + (v - 0.28)**2 < 0.045**2)
    dot3 = ((u - 0.65)**2 + (v - 0.35)**2 < 0.045**2)
    if dot1: return (255, 100, 100, 255)
    if dot2: return (100, 220, 100, 255)
    if dot3: return (100, 180, 255, 255)
    if in_palette:
        lum = int(220 + 35 * (1.0 - v))
        return (lum, lum, min(255, lum + 15), 255)
    return (0, 0, 0, 0)

def draw_item_wave(u, v, sx, sy, sw, sh):
    # Dual wave ribbons
    dy1 = abs(v - (0.44 + 0.14 * math.sin(u * 2.0 * math.pi)))
    dy2 = abs(v - (0.56 + 0.14 * math.sin(u * 2.0 * math.pi + 1.2)))
    in_w1 = (dy1 < 0.04) and (0.16 <= u <= 0.84)
    in_w2 = (dy2 < 0.04) and (0.16 <= u <= 0.84)
    if in_w1 or in_w2:
        return (235, 240, 255, 255)
    return (0, 0, 0, 0)

def draw_item_homemenu(u, v, sx, sy, sw, sh):
    # 4-applet square grid
    dx = abs((u - 0.5) % 0.22 - 0.11)
    dy = abs((v - 0.5) % 0.22 - 0.11)
    if 0.28 <= u <= 0.72 and 0.28 <= v <= 0.72:
        if dx < 0.085 and dy < 0.085:
            return (220, 230, 255, 255)
    return (0, 0, 0, 0)

def draw_item_reboot(u, v, sx, sy, sw, sh):
    # Circular restart arrow
    dx = u - 0.5
    dy = v - 0.5
    dist = math.sqrt(dx*dx + dy*dy)
    in_ring = (0.20 <= dist <= 0.28) and not (dx > 0 and abs(dy) < 0.08)
    in_arrow = (0.46 <= u <= 0.60 and 0.16 <= v <= 0.32) and (u - 0.46 < (0.32 - v) * 1.5)
    if in_ring or in_arrow:
        return (235, 240, 255, 255)
    return (0, 0, 0, 0)

def draw_item_folder(u, v, sx, sy, sw, sh):
    # Directory Folder with tab
    in_tab = (0.16 <= u <= 0.48) and (0.22 <= v <= 0.35)
    in_body = (0.16 <= u <= 0.84) and (0.32 <= v <= 0.76)
    if in_tab or in_body:
        lum = int(220 + 35 * (1.0 - v))
        return (lum, min(255, lum + 10), lum, 255)
    return (0, 0, 0, 0)

def draw_item_3dsx(u, v, sx, sy, sw, sh):
    # Diamond / Hex chip badge for 3DS homebrew
    dx = abs(u - 0.5)
    dy = abs(v - 0.5)
    in_badge = (dx + dy <= 0.38)
    if in_badge:
        if dx < 0.12 and dy < 0.12:
            return (60, 90, 140, 240)
        lum = int(220 + 35 * (1.0 - v))
        return (lum, lum, min(255, lum + 20), 255)
    return (0, 0, 0, 0)

def draw_item_nds(u, v, sx, sy, sw, sh):
    # Nintendo DS cartridge badge
    dx = abs(u - 0.5)
    dy = abs(v - 0.5)
    in_card = (dx < 0.26 and dy < 0.30)
    if in_card and v > 0.72 and int(u * 20) % 2 == 0:
        return (140, 150, 170, 255)
    if in_card:
        if dx < 0.18 and abs(v - 0.48) < 0.14:
            return (180, 40, 40, 240) # DS red label
        lum = int(220 + 35 * (1.0 - v))
        return (lum, lum, min(255, lum + 10), 255)
    return (0, 0, 0, 0)

# ═════════════════════════════════════════════════════════════════════════════
#  WAV Sound Synthesizer (PCM16 Mono @ 22050 Hz)
# ═════════════════════════════════════════════════════════════════════════════

def write_wav_pcm16(path, samples, sample_rate=22050):
    raw_samples = bytearray()
    for s in samples:
        clamped = max(-32768, min(32767, int(s * 32767)))
        raw_samples.extend(struct.pack('<h', clamped))

    header = struct.pack(
        '<4sI4s4sIHHIIHH4sI',
        b'RIFF',
        36 + len(raw_samples),
        b'WAVE',
        b'fmt ',
        16,
        1,              # PCM
        1,              # Mono
        sample_rate,
        sample_rate * 2,# Byte rate (16-bit mono = 2 bytes/sample)
        2,              # Block align
        16,             # Bits per sample
        b'data',
        len(raw_samples)
    )

    with open(path, 'wb') as f:
        f.write(header + raw_samples)

def synth_cursor(sr=22050):
    # Authentic PS3 navigation click: 35 ms metallic pulse with rapid exponential damping
    duration = 0.038
    n = int(sr * duration)
    samples = []
    for i in range(n):
        t = i / float(sr)
        val = (0.65 * math.sin(2.0 * math.pi * 2400.0 * t) +
               0.35 * math.sin(2.0 * math.pi * 3600.0 * t)) * math.exp(-125.0 * t)
        samples.append(val * 0.75)
    return samples

def synth_decide(sr=22050):
    # Authentic PS3 affirmative confirm chime: two upward sliding harmonious notes (200 ms)
    duration = 0.22
    n = int(sr * duration)
    samples = []
    for i in range(n):
        t = i / float(sr)
        progress = t / duration
        f1 = 780.0 + 160.0 * progress
        f2 = 1170.0 + 390.0 * progress
        val = (0.55 * math.sin(2.0 * math.pi * f1 * t) +
               0.45 * math.sin(2.0 * math.pi * f2 * t)) * math.exp(-16.0 * t)
        samples.append(val * 0.80)
    return samples

def synth_cancel(sr=22050):
    # Authentic PS3 back / cancel chime: downward slide from 1100 Hz to 580 Hz (140 ms)
    duration = 0.15
    n = int(sr * duration)
    samples = []
    for i in range(n):
        t = i / float(sr)
        progress = t / duration
        f = 1120.0 - 520.0 * progress
        val = (0.70 * math.sin(2.0 * math.pi * f * t) +
               0.30 * math.sin(4.0 * math.pi * f * t)) * math.exp(-22.0 * t)
        samples.append(val * 0.75)
    return samples

def synth_error(sr=22050):
    # PS3 buzzer error: dual dissonant tone (220 Hz + 233 Hz) with 24 Hz tremolo (180 ms)
    duration = 0.18
    n = int(sr * duration)
    samples = []
    for i in range(n):
        t = i / float(sr)
        trem = 0.75 + 0.25 * math.cos(2.0 * math.pi * 24.0 * t)
        val = 0.5 * (math.sin(2.0 * math.pi * 220.0 * t) +
                     math.sin(2.0 * math.pi * 233.0 * t)) * trem * math.exp(-11.0 * t)
        samples.append(val * 0.70)
    return samples

def synth_boot(sr=22050):
    # Warm PS3 acoustic orchestra chord (D-Major chord swelling and decaying over 1.4s)
    duration = 1.35
    n = int(sr * duration)
    samples = []
    for i in range(n):
        t = i / float(sr)
        # Chord tones: D4 (293.66 Hz), F#4 (369.99 Hz), A4 (440 Hz), D5 (587.33 Hz)
        tone = (0.32 * math.sin(2.0 * math.pi * 293.66 * t) +
                0.28 * math.sin(2.0 * math.pi * 369.99 * t) +
                0.24 * math.sin(2.0 * math.pi * 440.00 * t) +
                0.16 * math.sin(2.0 * math.pi * 587.33 * t))
        # Soft envelope: attack 0.12s, long warm decay
        attack = min(1.0, t / 0.12)
        decay = math.exp(-2.2 * t)
        samples.append(tone * attack * decay * 0.85)
    return samples

# ═════════════════════════════════════════════════════════════════════════════
#  Main Generation Flow
# ═════════════════════════════════════════════════════════════════════════════

def main():
    ps3_pack_icons = os.path.join(PROJECT_ROOT, "assets", "ps3_pack", "icons")
    ps3_pack_sounds = os.path.join(PROJECT_ROOT, "assets", "ps3_pack", "sounds")

    print("[1/4] Preparing Category Icons (80x80 RGBA PNG)...")
    cat_icons = [
        ("cat_settings.png",  draw_cat_settings),
        ("cat_cartridge.png", draw_cat_cartridge),
        ("cat_games.png",     draw_cat_games),
        ("cat_sd.png",        draw_cat_sd),
        ("cat_favorites.png", draw_cat_favorites),
    ]
    for filename, fn in cat_icons:
        src_path = os.path.join(ASSETS_ICONS_DIR, filename)
        dst_path = os.path.join(ROMFS_GFX_DIR, filename)
        thm_path = os.path.join(THEME_DIR, filename)
        pack_path = os.path.join(ps3_pack_icons, filename)

        if os.path.exists(pack_path):
            with open(pack_path, 'rb') as f_in:
                data = f_in.read()
                with open(src_path, 'wb') as f_out: f_out.write(data)
                with open(dst_path, 'wb') as f_out: f_out.write(data)
                with open(thm_path, 'wb') as f_out: f_out.write(data)
            print(f"  + Imported {filename} from PS3 pack")
        else:
            write_rgba_png(src_path, 80, 80, fn)
            with open(src_path, 'rb') as f_in:
                data = f_in.read()
                with open(dst_path, 'wb') as f_out: f_out.write(data)
                with open(thm_path, 'wb') as f_out: f_out.write(data)
            print(f"  + Generated {filename}")

    print("[2/4] Preparing Settings & Item Icons (64x64 RGBA PNG)...")
    item_icons = [
        ("item_autoboot.png", draw_item_autoboot),
        ("item_home.png",     draw_item_home),
        ("item_theme.png",    draw_item_theme),
        ("item_wave.png",     draw_item_wave),
        ("item_homemenu.png", draw_item_homemenu),
        ("item_reboot.png",   draw_item_reboot),
        ("item_folder.png",   draw_item_folder),
        ("item_3dsx.png",     draw_item_3dsx),
        ("item_nds.png",      draw_item_nds),
    ]
    for filename, fn in item_icons:
        src_path = os.path.join(ASSETS_ICONS_DIR, filename)
        dst_path = os.path.join(ROMFS_GFX_DIR, filename)
        thm_path = os.path.join(THEME_DIR, filename)
        pack_path = os.path.join(ps3_pack_icons, filename)

        if os.path.exists(pack_path):
            with open(pack_path, 'rb') as f_in:
                data = f_in.read()
                with open(src_path, 'wb') as f_out: f_out.write(data)
                with open(dst_path, 'wb') as f_out: f_out.write(data)
                with open(thm_path, 'wb') as f_out: f_out.write(data)
            print(f"  + Imported {filename} from PS3 pack")
        else:
            write_rgba_png(src_path, 64, 64, fn)
            with open(src_path, 'rb') as f_in:
                data = f_in.read()
                with open(dst_path, 'wb') as f_out: f_out.write(data)
                with open(thm_path, 'wb') as f_out: f_out.write(data)
            print(f"  + Generated {filename}")

    print("[2.5/4] Preparing PSP/PS3 Battery Icons (24x12 RGBA PNG)...")
    from PIL import Image
    src_batt = os.path.join(PROJECT_ROOT, "assets", "psp_battery.png")
    if os.path.exists(src_batt):
        src_b = Image.open(src_batt).convert("RGBA")
    else:
        src_b = Image.new("RGBA", (24, 12), (0, 0, 0, 0))

    # b0: empty (no inner bars)
    b0 = src_b.copy()
    for y in range(2, 10):
        for x in range(5, 21):
            b0.putpixel((x, y), (0, 0, 0, 0))

    # b1: 1 bar (keep bar 1, clear bar 2 and 3)
    b1 = src_b.copy()
    for y in range(2, 10):
        for x in range(11, 21):
            b1.putpixel((x, y), (0, 0, 0, 0))

    # b2: 2 bars (keep bar 1 and 2, clear bar 3)
    b2 = src_b.copy()
    for y in range(2, 10):
        for x in range(16, 21):
            b2.putpixel((x, y), (0, 0, 0, 0))

    # b3: 3 bars (full battery)
    b3 = src_b.copy()

    # b_chg: lightning bolt inside empty battery
    b_chg = b0.copy()
    bolt = [
        (13, 2), (14, 2),
        (12, 3), (13, 3),
        (11, 4), (12, 4), (13, 4),
        (9, 5), (10, 5), (11, 5), (12, 5), (13, 5), (14, 5),
                  (12, 6), (13, 6),
                 (11, 7), (12, 7),
                (10, 8), (11, 8),
                (9, 9)
    ]
    for (x, y) in bolt:
        b_chg.putpixel((x, y), (255, 255, 255, 255))

    battery_icons = [
        ("battery_0.png", b0),
        ("battery_1.png", b1),
        ("battery_2.png", b2),
        ("battery_3.png", b3),
        ("battery_charge.png", b_chg),
    ]
    for filename, b_img in battery_icons:
        for target_dir in [ASSETS_ICONS_DIR, ROMFS_GFX_DIR, THEME_DIR]:
            p = os.path.join(target_dir, filename)
            b_img.save(p)
        print(f"  + Generated {filename} (PSP authentic battery)")

    print("[3/4] Compiling Spritesheet via tex3ds...")
    t3s_content = "--atlas -f rgba8888 -z auto\n"
    for filename, _ in cat_icons + item_icons + battery_icons:
        t3s_content += f"{filename}\n"

    t3s_path = os.path.join(ROMFS_GFX_DIR, "icons.t3s")
    t3x_path = os.path.join(ROMFS_GFX_DIR, "icons.t3x")
    h_path   = os.path.join(SOURCE_DIR, "icons_sheet.h")

    with open(t3s_path, 'w') as f:
        f.write(t3s_content)

    tex3ds_bin = "/opt/devkitpro/tools/bin/tex3ds"
    if os.path.exists(tex3ds_bin):
        cmd = [tex3ds_bin, "-i", "icons.t3s", "-o", "icons.t3x", "-H", h_path]
        res = subprocess.run(cmd, cwd=ROMFS_GFX_DIR, capture_output=True, text=True)
        if res.returncode == 0:
            print("  + Successfully compiled icons.t3x and generated icons_sheet.h")
        else:
            print(f"  ! tex3ds failed: {res.stderr}")
            sys.exit(1)
    else:
        print("  ! tex3ds binary not found in /opt/devkitpro/tools/bin")

    print("[4/4] Deploying PS3 UI Sound Effects (PCM16 WAV @ 22050 Hz)...")
    sounds = [
        ("cursor.wav", synth_cursor),
        ("decide.wav", synth_decide),
        ("cancel.wav", synth_cancel),
        ("error.wav",  synth_error),
        ("boot.wav",   synth_boot),
    ]
    for filename, fn in sounds:
        src_path = os.path.join(ASSETS_SOUNDS_DIR, filename)
        dst_path = os.path.join(ROMFS_SOUNDS_DIR, filename)
        thm_path = os.path.join(THEME_DIR, filename)
        pack_path = os.path.join(ps3_pack_sounds, filename)

        if os.path.exists(pack_path):
            with open(pack_path, 'rb') as f_in:
                data = f_in.read()
                with open(src_path, 'wb') as f_out: f_out.write(data)
                with open(dst_path, 'wb') as f_out: f_out.write(data)
                with open(thm_path, 'wb') as f_out: f_out.write(data)
            print(f"  + Imported {filename} from PS3 pack")
        else:
            samples = fn(22050)
            write_wav_pcm16(src_path, samples, 22050)
            with open(src_path, 'rb') as f_in:
                data = f_in.read()
                with open(dst_path, 'wb') as f_out: f_out.write(data)
                with open(thm_path, 'wb') as f_out: f_out.write(data)
            print(f"  + Synthesized {filename} ({len(samples)} samples)")

    print("\n=> All authentic PS3 assets successfully generated and deployed!")

if __name__ == '__main__':
    main()

