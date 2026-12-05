#!/usr/bin/env python3
"""Grab frames from the ESP32-CAM over serial and save them as PNG / JPEG.

The board must run firmware that answers 'c' with:
    IMG <width> <height> <bytes> [format]\n<raw pixels>

format is gray, rgb565 or jpeg. If it is missing, it is guessed from the size:
    bytes == w*h    -> gray   (1 byte per pixel)
    bytes == w*h*2  -> rgb565 (2 bytes per pixel, big-endian, as esp32-camera sends it)

Usage:
    python capture.py                       # one image -> captures/img_<time>.png
    python capture.py -n 20 -o data/thumbs  # 20 images, one per second
    python capture.py --scale 4             # also save a 4x enlarged copy to look at

Only needs pyserial (already installed with PlatformIO:
    ~/.platformio/penv/bin/python capture.py)
"""
import argparse
import os
import struct
import sys
import time
import zlib

import serial


def write_png(path, width, height, pixels, channels=1):
    """Write an 8-bit grayscale (channels=1) or RGB (channels=3) PNG, stdlib only."""
    stride = width * channels
    raw = b"".join(b"\x00" + pixels[y * stride:(y + 1) * stride] for y in range(height))
    color_type = 0 if channels == 1 else 2

    def chunk(tag, data):
        c = tag + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, color_type, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 9)))
        f.write(chunk(b"IEND", b""))


def rgb565_to_rgb888(data):
    """Unpack 16-bit RGB565 (high byte first) into 3 bytes per pixel."""
    out = bytearray()
    for i in range(0, len(data), 2):
        v = (data[i] << 8) | data[i + 1]
        r, g, b = (v >> 11) & 0x1F, (v >> 5) & 0x3F, v & 0x1F
        out += bytes(((r * 255) // 31, (g * 255) // 63, (b * 255) // 31))
    return bytes(out)


def upscale(pixels, width, height, k, channels=1):
    """Nearest-neighbour enlarge so a 96x96 image is visible on screen."""
    out = bytearray()
    stride = width * channels
    for y in range(height):
        row = pixels[y * stride:(y + 1) * stride]
        big_row = b"".join(row[x * channels:(x + 1) * channels] * k for x in range(width))
        out += big_row * k
    return bytes(out)


def grab(ser, timeout=5.0):
    ser.reset_input_buffer()
    ser.write(b"c")
    deadline = time.time() + timeout
    while time.time() < deadline:
        line = ser.readline()
        if line.startswith(b"IMG "):
            parts = line.split()
            w, h, n = map(int, parts[1:4])
            data = ser.read(n)
            if len(data) != n:
                raise IOError(f"got {len(data)} of {n} bytes")
            if len(parts) > 4:
                fmt = parts[4].decode()
            elif n == w * h:
                fmt = "gray"
            elif n == w * h * 2:
                fmt = "rgb565"
            else:
                fmt = "jpeg"
            return w, h, fmt, data
        if line.startswith(b"ERR"):
            raise IOError(line.decode().strip())
    raise TimeoutError("no image from board - is the firmware running (IO0 not grounded, RST pressed)?")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-p", "--port", default="/dev/ttyUSB0")
    ap.add_argument("-n", "--count", type=int, default=1, help="number of images")
    ap.add_argument("-i", "--interval", type=float, default=1.0, help="seconds between images")
    ap.add_argument("-o", "--outdir", default="captures")
    ap.add_argument("--scale", type=int, default=0, help="also save an enlarged copy (e.g. 4)")
    args = ap.parse_args()

    os.makedirs(args.outdir, exist_ok=True)
    ser = serial.Serial()
    ser.port, ser.baudrate, ser.timeout = args.port, 115200, 2
    ser.dtr = ser.rts = False  # don't let the adapter touch the reset lines
    ser.open()

    for i in range(args.count):
        w, h, fmt, data = grab(ser)
        name = time.strftime("img_%Y%m%d_%H%M%S") + f"_{i:03d}"
        if fmt == "jpeg":
            # Already compressed by the camera: just store it.
            path = os.path.join(args.outdir, name + ".jpg")
            with open(path, "wb") as f:
                f.write(data)
            print(f"[{i + 1}/{args.count}] {path}  ({w}x{h}, jpeg, {len(data)} bytes)")
        else:
            if fmt == "rgb565":
                px, ch = rgb565_to_rgb888(data), 3
            else:
                px, ch = data, 1
            path = os.path.join(args.outdir, name + ".png")
            write_png(path, w, h, px, ch)
            msg = f"[{i + 1}/{args.count}] {path}  ({w}x{h}, {fmt}, mean {sum(px) // len(px)})"
            if args.scale > 1:
                big = os.path.join(args.outdir, name + f"_x{args.scale}.png")
                write_png(big, w * args.scale, h * args.scale, upscale(px, w, h, args.scale, ch), ch)
                msg += f"  + {big}"
            print(msg)
        if i + 1 < args.count:
            time.sleep(args.interval)


if __name__ == "__main__":
    sys.exit(main())
