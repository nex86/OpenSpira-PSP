#!/usr/bin/env python3
"""Compares the remaster's movies with the disc's, both made by ffxprep.exe (--ps2 --hd ... --untested), and writes the lines for ffxprep/HdTiming.cs.

usage: compare_movies.py <folder OPENSPIRA/MOVIES> <ffmpeg.exe> [numbers]
Sound: the distance in time of windows at the start, in the middle and at the end (cross correlation). Pictures: small grey copies 25 times a second, the
middle three quarters of the disc's picture against the whole of the remaster's."""
import os, subprocess, sys
import numpy as np

RATE, FPS, W, H = 8000, 25, 32, 18


def index(folder):
    out = {}
    for l in open(os.path.join(folder, "index.txt")):
        w = l.split()
        if w[0] == "movie":
            out[int(w[1])] = (os.path.join(folder, w[3]), int(w[6]), int(w[7]) / int(w[8]))
    return out


def raw(ffmpeg, *a):
    return subprocess.run([ffmpeg, "-v", "error", *a, "-"], stdout=subprocess.PIPE, check=True).stdout


def sound(ffmpeg, f):
    a = raw(ffmpeg, "-i", f, "-map", "0:a:0?", "-ac", "1", "-ar", str(RATE), "-f", "f32le")
    return np.frombuffer(a, np.float32) if a else np.zeros(0, np.float32)


def pictures(ffmpeg, f, crop):
    a = np.frombuffer(raw(ffmpeg, "-i", f, "-vf", "crop=%s,scale=%d:%d:flags=area,format=gray,fps=%d" % (crop, W, H, FPS), "-f", "rawvideo"), np.uint8)
    a = a.reshape(-1, W * H).astype(np.float32)
    a = a - a.mean(1, keepdims=True)
    return a / np.maximum(np.sqrt((a * a).sum(1, keepdims=True)), 20)


def lag(a, b, at, size, reach):
    """milliseconds by which b is later than a around the sample at, and how sure (1 = the same)"""
    x = a[at:at + size]
    lo = max(0, at - reach)
    y = b[lo:at + size + reach]
    if len(x) < size or len(y) < size or x.std() < 1e-3:
        return None
    n = 1 << (len(x) + len(y)).bit_length()
    c = np.fft.irfft(np.fft.rfft(y, n) * np.conj(np.fft.rfft(x, n)), n)[:len(y) - size + 1]
    e = np.cumsum(np.concatenate(([0], y.astype(np.float64) ** 2)))
    c = c / np.sqrt(np.maximum((e[size:size + len(c)] - e[:len(c)]) * (x.astype(np.float64) ** 2).sum(), 1e-9))
    k = int(np.argmax(c))
    return (lo + k - at) * 1000 / RATE, float(c[k])


def film(a, b, at, size, reach):
    x = a[at:at + size]
    best = (0, -1)
    if len(x) < size:
        return None
    for d in range(-reach, reach + 1):
        if at + d >= 0 and at + d + size <= len(b):
            s = float((x * b[at + d:at + d + size]).sum(1).mean())
            best = max(best, (d, s), key=lambda v: v[1])
    return best[0] * 1000 / FPS, best[1]


def main():
    folder, ffmpeg = sys.argv[1:3]
    ps2, hd = index(folder + "/PS2"), index(folder + "/HD")
    numbers = [int(n) for n in sys.argv[3:]] or sorted(set(ps2) & set(hd))
    lines = []
    for n in numbers:
        a, b = sound(ffmpeg, ps2[n][0]), sound(ffmpeg, hd[n][0])
        v, w = pictures(ffmpeg, ps2[n][0], "362:204:59:34"), pictures(ffmpeg, hd[n][0], "480:270:0:1")
        seconds = (ps2[n][1] / ps2[n][2], hd[n][1] / hd[n][2])
        window = min(4.0, seconds[0] / 4)
        spots = [0.0, 0.25, 0.5, 0.75, 1.0]
        s = [lag(a, b, int((seconds[0] - window) * p * RATE), int(window * RATE), RATE * 2) for p in spots]
        f = [film(v, w, int((len(v) - window * FPS) * p), int(window * FPS), 50) for p in spots]
        good_s = [x[0] for x in s if x and x[1] > 0.5]
        good_f = [x[0] for x in f if x and x[1] > 0.8]
        sure = good_s if len(good_s) >= 3 else good_f
        cue = float(np.median(sure)) if sure else 0
        same = len(sure) >= 3 and max(sure) - min(sure) <= 45 and all(abs(x - cue) <= 60 for x in good_f)
        print("%3d %s cue %6.1f  length %7.2f %7.2f  sound %s  film %s" % (n, "same  " if same else "DIFFER", cue, *seconds, " ".join("%7.1f/%.2f" % x if x else "      -     " for x in s),
              " ".join("%5.0f/%.2f" % x if x else "    -     " for x in f)), flush=True)
        lines.append("        [%d] = (%s, %d, %d)," % (n, "true" if same else "false", round(cue), hd[n][1]))
    print("\n".join(lines))


main()
