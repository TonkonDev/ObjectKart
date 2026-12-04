#!/usr/bin/env python3
"""Convert .wav files under Content/ to .ogg (preferred) or cooked .pcm fallback.

Ogg Vorbis is the canonical cross-platform/mod format. When ffmpeg is available
we emit .ogg (22050 Hz mono for SFX, 44100 Hz stereo for Music). Otherwise we
fall back to the cooked .pcm format so the game still has something to load.
"""
import os, struct, wave, sys, shutil, subprocess

ROOT = os.path.join(os.path.dirname(__file__), "..", "Content")

def to_mono_s16(path):
    with wave.open(path, "rb") as w:
        rate = w.getframerate()
        channels = w.getnchannels()
        width = w.getsampwidth()
        raw = w.readframes(w.getnframes())
    if width == 2:
        samples = list(struct.unpack("<%dh" % (len(raw)//2), raw))
    elif width == 1:
        samples = [(b - 128) * 256 for b in raw]
    else:
        samples = list(struct.unpack("<%dh" % (len(raw)//2), raw))
    if channels > 1:
        mono = []
        for i in range(0, len(samples), channels):
            chunk = samples[i:i+channels]
            mono.append(int(sum(chunk)/len(chunk)))
        samples = mono
    return rate, samples

def convert_pcm(path):
    rate, samples = to_mono_s16(path)
    out = path[:-4] + ".pcm" if path.lower().endswith(".wav") else path + ".pcm"
    with open(out, "wb") as f:
        f.write(b"OKPC")
        f.write(struct.pack("<II", rate, len(samples)))
        f.write(struct.pack("<%dh" % len(samples), *samples))
    print("pcm:", path, "->", out, len(samples), "samples @", rate)

def is_music(path):
    return "music" in path.lower().replace("\\", "/").split("/")

def convert_ogg(path, ffmpeg):
    out = path[:-4] + ".ogg" if path.lower().endswith(".wav") else path + ".ogg"
    if is_music(path):
        cmd = [ffmpeg, "-y", "-i", path, "-ar", "44100", "-ac", "2", "-c:a", "libvorbis", "-q:a", "4", out]
    else:
        cmd = [ffmpeg, "-y", "-i", path, "-ar", "22050", "-ac", "1", "-c:a", "libvorbis", "-q:a", "4", out]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print("ogg:", path, "->", out)

def main():
    ffmpeg = shutil.which("ffmpeg") or shutil.which("oggenc")
    # oggenc path not fully wired; prefer ffmpeg.
    if ffmpeg and "oggenc" in os.path.basename(ffmpeg):
        ffmpeg = None
    if ffmpeg:
        print("using ffmpeg for Ogg Vorbis encoding")
    else:
        print("ffmpeg not found; falling back to .pcm (install ffmpeg for .ogg output)")
    for root, _, files in os.walk(ROOT):
        for name in files:
            if name.lower().endswith(".wav"):
                full = os.path.join(root, name)
                if os.path.getsize(full) < 200:
                    continue
                try:
                    if ffmpeg:
                        convert_ogg(full, ffmpeg)
                    else:
                        convert_pcm(full)
                except Exception as e:
                    print("failed", full, e)
                    convert_pcm(full)

if __name__ == "__main__":
    main()
