#pragma once

#include <string>
#include <vector>

namespace ok {

// Platform-neutral Ogg Vorbis decode result. Samples are always mono s16 at the
// file's own sample rate; the audio mixer handles device-rate conversion via
// SoundBuffer::rateScale, exactly as it does for WAV input.
struct OggAudio {
    std::vector<short> samples;
    int sampleRate = 0;
};

// Decodes a complete in-memory Ogg Vorbis stream. On failure returns false and
// writes a human-readable reason into `error`.
bool decodeOggMemory(const unsigned char* data, int length, OggAudio& out,
                     std::string& error);

} // namespace ok
