#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Extract the BerryOS wordmark frame from the reference PPTX animation.

Source: L:/常用/tb/新建 PPTX 演示文稿.mp4 (1920x1080@30fps, 5 s).
The wordmark "Berry ÖS" is centred with a blue orb dot below it; the frame
where the orb has risen into place (t ≈ 2.7 s) is the settled composition.

The crop is centred on the glyph bounding box and padded so the orb's dot
is not clipped.  Output: tools/assets/splash_logo.png (RGB on black).

Usage:
    python tools/extract_splash_frame.py [--src VIDEO] [--out PNG]
"""
import argparse
import os

import cv2
import numpy as np
from PIL import Image

DEFAULT_SRC = r"L:\常用\tb\新建 PPTX 演示文稿.mp4"
DEFAULT_OUT = os.path.join("tools", "assets", "splash_logo.png")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default=DEFAULT_SRC)
    ap.add_argument("--out", default=DEFAULT_OUT)
    ap.add_argument("--frame", type=int, default=80,
                    help="frame index to grab (0..151)")
    args = ap.parse_args()

    cap = cv2.VideoCapture(args.src)
    total = int(cap.get(cv2.CAP_PROP_FRAME_COUNT))
    if args.frame >= total:
        args.frame = total - 1
    cap.set(cv2.CAP_PROP_POS_FRAMES, args.frame)
    ok, frame = cap.read()
    cap.release()
    if not ok:
        raise SystemExit("could not read frame %d" % args.frame)

    # frame is BGR; the composition is black bg + blue glyphs + blue orb.
    # Find the ink bounding box (everything meaningfully non-black).
    gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
    mask = gray > 40                      # catches the blue glyphs and orb
    ys, xs = np.where(mask)
    if len(xs) == 0:
        raise SystemExit("frame %d has no ink" % args.frame)
    x0, x1 = int(xs.min()), int(xs.max())
    y0, y1 = int(ys.min()), int(ys.max())

    # Pad symmetrically (~7% of box) so glyph edges and the orb dot breathe.
    pw = max(8, (x1 - x0) * 7 // 100)
    ph = max(8, (y1 - y0) * 7 // 100)
    H, W = gray.shape
    cx0, cx1 = max(0, x0 - pw), min(W - 1, x1 + pw)
    cy0, cy1 = max(0, y0 - ph), min(H - 1, y1 + ph)

    crop = frame[cy0:cy1 + 1, cx0:cx1 + 1]
    rgb = cv2.cvtColor(crop, cv2.COLOR_BGR2RGB)
    im = Image.fromarray(rgb)
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    im.save(args.out)
    print("frame %d  ink bbox (%d,%d)..(%d,%d)  crop %dx%d  -> %s"
          % (args.frame, x0, y0, x1, y1, im.width, im.height, args.out))
    print("sanity: max=%d  p95=%d  bright(>=200)=%d px"
          % (rgb.max(), np.percentile(rgb, 95), int((rgb >= 200).sum())))


if __name__ == "__main__":
    main()
