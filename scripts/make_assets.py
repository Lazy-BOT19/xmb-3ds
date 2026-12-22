#!/usr/bin/env python3
"""
Generate minimal valid 256x128 banner PNG and silent WAV for 3DS bannertool.
"""
import sys
import struct
import zlib

def make_banner_png(path):
    width, height = 256, 128
    header = b'\x89PNG\r\n\x1a\n'
    ihdr_data = struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)
    ihdr = struct.pack('>I', len(ihdr_data)) + b'IHDR' + ihdr_data + struct.pack('>I', zlib.crc32(b'IHDR' + ihdr_data))

    raw = bytearray()
    for y in range(height):
        raw.append(0)  # filter type
        for x in range(width):
            factor = (x / float(width) + y / float(height)) * 0.5
            r = int(35 * (1.0 - factor * 0.3))
            g = int(55 * (1.0 - factor * 0.3))
            b = int(120 * (1.0 - factor * 0.3))
            raw.extend([r, g, b])

    comp = zlib.compress(bytes(raw), 9)
    idat = struct.pack('>I', len(comp)) + b'IDAT' + comp + struct.pack('>I', zlib.crc32(b'IDAT' + comp))
    iend = struct.pack('>I', 0) + b'IEND' + struct.pack('>I', zlib.crc32(b'IEND'))

    with open(path, 'wb') as f:
        f.write(header + ihdr + idat + iend)

def make_silent_wav(path):
    num_samples = 2205  # ~0.1s silence
    data = b'\x00\x00' * num_samples
    wav_header = struct.pack(
        '<4sI4s4sIHHIIHH4sI',
        b'RIFF',
        36 + len(data),
        b'WAVE',
        b'fmt ',
        16,
        1,      # PCM
        1,      # mono
        22050,  # rate
        44100,  # byte rate
        2,      # block align
        16,     # bits
        b'data',
        len(data)
    )
    with open(path, 'wb') as f:
        f.write(wav_header + data)

if __name__ == '__main__':
    if len(sys.argv) < 3:
        print("Usage: make_assets.py <output_png> <output_wav>")
        sys.exit(1)
    make_banner_png(sys.argv[1])
    make_silent_wav(sys.argv[2])

