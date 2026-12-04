#!/usr/bin/env python3
"""Convert .wav files under Content/ to cooked .pcm (raw mono s16) for fast loading."""
import os, struct, wave, sys

ROOT = os.path.join(os.path.dirname(__file__), "..", "Content")

def convert(path):
    with wave.open(path, "rb") as w:
        rate = w.getframerate()
        channels = w.getnchannels()
        width = w.getsampwidth()
        nframes = w.getnframes()
        raw = w.readframes(nframes)
    # Convert to mono s16
    if width == 2:
        samples = struct.unpack("<%dh" % (len(raw)//2), raw)
    elif width == 1:
        samples = [ (b - 128) * 256 for b in raw ]
    else:
        # fallback: treat as s16
        samples = struct.unpack("<%dh" % (len(raw)//2), raw)
    if channels > 1:
        mono = []
        for i in range(0, len(samples), channels):
            chunk = samples[i:i+channels]
            mono.append(int(sum(chunk)/channels))
        samples = mono
    # write .pcm
    out = path[:-4] + ".pcm" if path.lower().endswith(".wav") else path + ".pcm"
    with open(out, "wb") as f:
        f.write(b"OKPC")
        f.write(struct.pack("<II", rate, len(samples)))
        f.write(struct.pack("<%dh" % len(samples), *samples))
    print("converted", path, "->", out, len(samples), "samples @", rate)

def main():
    for root, _, files in os.walk(ROOT):
        for name in files:
            if name.lower().endswith(".wav"):
                full = os.path.join(root, name)
                # skip tiny placeholder wavs
                if os.path.getsize(full) < 200:
                    continue
                convert(full)

if __name__ == "__main__":
    main()
