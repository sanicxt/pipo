#!/usr/bin/env python3
"""Compare two face_sim frame dumps pixel by pixel.

    diff.py a.bin b.bin [--sheet out.png] [--quiet]

Prints how many frames differ and by how many pixels. Exit code is 1 when
anything differs. --sheet writes the worst frames side by side: A, B and
a diff (red = only in A, green = only in B).
"""
import argparse
import sys

W, H, FRAME = 128, 64, 1024


def frames(path):
    data = open(path, "rb").read()
    return [data[i:i + FRAME] for i in range(0, len(data) - FRAME + 1, FRAME)]


def popcount_xor(a, b):
    return sum(bin(x ^ y).count("1") for x, y in zip(a, b))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--sheet")
    ap.add_argument("--worst", type=int, default=8)
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    fa, fb = frames(args.a), frames(args.b)
    n = min(len(fa), len(fb))
    diffs = [(i, popcount_xor(fa[i], fb[i])) for i in range(n)]
    changed = [(i, d) for i, d in diffs if d]
    total = sum(d for _, d in changed)
    status = "same" if not changed and len(fa) == len(fb) else "DIFF"
    msg = f"{status}: {len(changed)}/{n} frames differ, {total} px total"
    if len(fa) != len(fb):
        msg += f", frame count {len(fa)} vs {len(fb)}"
    if changed:
        worst = max(changed, key=lambda t: t[1])
        msg += f", worst frame #{worst[0]} ({worst[1]} px)"
    print(msg)

    if args.sheet and changed:
        from PIL import Image, ImageDraw

        def img(buf, on):
            im = Image.new("RGB", (W, H), (0, 0, 0))
            px = im.load()
            for page in range(H // 8):
                for x in range(W):
                    byte = buf[page * W + x]
                    for bit in range(8):
                        if byte & (1 << bit):
                            px[x, page * 8 + bit] = on
            return im

        def diff_img(a, b):
            im = Image.new("RGB", (W, H), (0, 0, 0))
            px = im.load()
            for page in range(H // 8):
                for x in range(W):
                    ba, bb = a[page * W + x], b[page * W + x]
                    for bit in range(8):
                        m = 1 << bit
                        if ba & m and bb & m:
                            px[x, page * 8 + bit] = (90, 90, 90)
                        elif ba & m:
                            px[x, page * 8 + bit] = (255, 60, 60)
                        elif bb & m:
                            px[x, page * 8 + bit] = (60, 255, 60)
            return im

        picks = sorted(changed, key=lambda t: -t[1])[:args.worst]
        picks.sort()
        s, pad = 2, 14
        sheet = Image.new("RGB", (3 * (W * s + 4), len(picks) * (H * s + pad)), (40, 40, 40))
        d = ImageDraw.Draw(sheet)
        for row, (i, px) in enumerate(picks):
            y = row * (H * s + pad)
            for col, im in enumerate((img(fa[i], (120, 200, 255)), img(fb[i], (120, 200, 255)),
                                      diff_img(fa[i], fb[i]))):
                sheet.paste(im.resize((W * s, H * s), Image.NEAREST), (col * (W * s + 4), y + pad))
            d.text((2, y + 1), f"#{i}  {px} px   (A | B | diff: red=A only, green=B only)",
                   fill=(230, 230, 230))
        sheet.save(args.sheet)
        if not args.quiet:
            print(f"diff sheet -> {args.sheet}")

    sys.exit(1 if status == "DIFF" else 0)


if __name__ == "__main__":
    main()
