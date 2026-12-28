#!/usr/bin/env python3
"""Writes the audio files in tests/host/media/data. Run once by hand (needs
ffmpeg); the results are committed. NAME.pcm holds 16-bit samples: for FLAC the
exact source, for MP3 what ffmpeg's decoder makes of the file."""
import math, os, random, struct, subprocess

d = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")
os.makedirs(d, exist_ok=True)

def signal(n, ch, kind):
    r = random.Random(n + ch)
    out = []
    for i in range(n):
        for c in range(ch):
            if kind == "noise": v = r.randrange(-32768, 32768)
            elif kind == "silence": v = 0
            elif kind == "coarse": v = (int(9000 * math.sin(i / (7.0 + c))) >> 5) << 5
            else: v = int(9000 * math.sin(i / (7.0 + c)) + 5000 * math.sin(i / 2.3) + r.randrange(-200, 200))
            out.append(v)
    return struct.pack("<%dh" % len(out), *out)

def ffmpeg(*a, data=None):
    return subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", *a],
                          input=data, stdout=subprocess.PIPE, check=True).stdout

def raw(ch, rate): return ["-f", "s16le", "-ar", str(rate), "-ac", str(ch), "-i", "pipe:0"]

for name, n, ch, rate, kind, opt in [
        ("fmix", 5000, 2, 44100, "mix", ["-compression_level", "8"]),
        ("ffixed", 3000, 2, 48000, "mix", ["-compression_level", "0"]),
        ("flpc", 5000, 2, 44100, "mix", ["-compression_level", "12", "-lpc_type", "cholesky"]),
        ("fmono", 3000, 1, 8000, "mix", ["-frame_size", "1000"]),
        ("fnoise", 1500, 2, 44100, "noise", []),
        ("fsilent", 3000, 2, 44100, "silence", []),
        ("fwasted", 3000, 1, 22050, "coarse", [])]:
    pcm = signal(n, ch, kind)
    ffmpeg(*raw(ch, rate), *opt, "-c:a", "flac", os.path.join(d, name + ".flac"), data=pcm)
    open(os.path.join(d, name + ".pcm"), "wb").write(pcm)
# 24 bits: the source's low byte must be dropped, the top 16 kept
pcm = signal(3000, 2, "mix")
wide = b"".join(b"\x00" + bytes([(i * 7) & 255]) + pcm[i:i + 2] for i in range(0, len(pcm), 2))
ffmpeg("-f", "s32le", "-ar", "96000", "-ac", "2", "-i", "pipe:0", "-c:a", "flac",
       "-sample_fmt", "s32", os.path.join(d, "f24.flac"), data=wide)
open(os.path.join(d, "f24.pcm"), "wb").write(pcm)

for name, ch, rate, opt in [
        ("m441", 2, 44100, ["-b:a", "128k"]),
        ("mmono", 1, 22050, ["-b:a", "48k"]),
        ("mlow", 1, 8000, ["-b:a", "16k"]),
        ("mvbr", 2, 48000, ["-q:a", "2"]),
        ("mtag", 2, 44100, ["-b:a", "320k", "-id3v2_version", "3", "-metadata", "title=" + "\u00ff" * 3000,
                            "-write_id3v1", "1"])]:
    path = os.path.join(d, name + ".mp3")
    ffmpeg(*raw(ch, rate), "-c:a", "libmp3lame", *opt, path, data=signal(int(rate * 0.15), ch, "mix"))
    open(os.path.join(d, name + ".pcm"), "wb").write(ffmpeg("-i", path, "-f", "s16le", "pipe:1"))
