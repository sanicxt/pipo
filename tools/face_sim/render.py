#!/usr/bin/env python3
"""Turn face_sim frame dumps into an animated GIF and a contact sheet.

    render.py frames.bin out_prefix [--scale 4] [--every 6] [--start N --end M]
    render.py frames.bin out_prefix --labeled     # sheet of labelled frames only

Writes out_prefix.gif (OLED-blue on black, scaled) and out_prefix_sheet.png
(every Nth frame in a grid, with frame numbers).
"""
import argparse
import os

from PIL import Image, ImageDraw

W, H = 128, 64
ON = (120, 200, 255)
OFF = (4, 8, 16)


def decode(buf):
    img = Image.new("RGB", (W, H), OFF)
    px = img.load()
    for page in range(H // 8):
        row = buf[page * W:(page + 1) * W]
        for x, byte in enumerate(row):
            if byte:
                for bit in range(8):
                    if byte & (1 << bit):
                        px[x, page * 8 + bit] = ON
    return img


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("frames")
    ap.add_argument("out")
    ap.add_argument("--scale", type=int, default=4)
    ap.add_argument("--every", type=int, default=6)
    ap.add_argument("--cols", type=int, default=6)
    ap.add_argument("--start", type=int, default=0, help="first frame for the sheet")
    ap.add_argument("--end", type=int, default=None, help="last frame (exclusive)")
    ap.add_argument("--no-gif", action="store_true")
    ap.add_argument("--labeled", action="store_true",
                    help="sheet shows only frames listed in <frames>.labels")
    args = ap.parse_args()

    data = open(args.frames, "rb").read()
    frames = [decode(data[i:i + 1024]) for i in range(0, len(data) - 1023, 1024)]
    if not frames:
        raise SystemExit("no frames")

    s = args.scale
    if not args.no_gif:
        big = [f.resize((W * s, H * s), Image.NEAREST) for f in frames]
        big[0].save(args.out + ".gif", save_all=True, append_images=big[1:],
                    duration=33, loop=0)

    labels = {}
    if os.path.exists(args.frames + ".labels"):
        for line in open(args.frames + ".labels"):
            idx, _, name = line.strip().partition(" ")
            if idx:
                labels[int(idx)] = name
    end = len(frames) if args.end is None else min(args.end, len(frames))
    if args.labeled:
        picks = [i for i in sorted(labels) if args.start <= i < end]
    else:
        picks = list(range(args.start, end, args.every))
    if not picks:
        raise SystemExit(f"no frames selected for the sheet ({len(frames)} frames, {len(labels)} labels)")
    cols = args.cols
    rows = (len(picks) + cols - 1) // cols
    cs = 2
    pad = 14
    sheet = Image.new("RGB", (cols * (W * cs + 4), rows * (H * cs + pad)), (40, 40, 40))
    draw = ImageDraw.Draw(sheet)
    for n, idx in enumerate(picks):
        x = (n % cols) * (W * cs + 4)
        y = (n // cols) * (H * cs + pad)
        sheet.paste(frames[idx].resize((W * cs, H * cs), Image.NEAREST), (x, y + pad))
        tag = f"#{idx} {labels[idx]}" if idx in labels else f"#{idx}"
        draw.text((x + 2, y + 1), tag, fill=(230, 230, 230))
    sheet.save(args.out + "_sheet.png")
    print(f"{len(frames)} frames -> {args.out}.gif, {args.out}_sheet.png")


if __name__ == "__main__":
    main()
