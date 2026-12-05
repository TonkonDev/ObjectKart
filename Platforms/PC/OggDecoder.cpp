#include "OggDecoder.h"

// stb_vorbis is a single-file public-domain decoder (v1.22). Keeping the whole
// implementation in this translation unit means no new link dependency, so the
// same source can be compiled into the PC and 3DS targets.
extern "C" {
#include "stb_vorbis.c"
}

namespace ok {

bool decodeOggMemory(const unsigned char* data, int length, OggAudio& out,
                     std::string& error)
{
    out = OggAudio();
    if (!data || length <= 0) {
        error = "empty Ogg stream";
        return false;
    }

    int openError = 0;
    stb_vorbis* decoder = stb_vorbis_open_memory(data, length, &openError, nullptr);
    if (!decoder) {
        error = "stb_vorbis_open_memory failed (code " + std::to_string(openError) + ")";
        return false;
    }

    const stb_vorbis_info info = stb_vorbis_get_info(decoder);
    const int channels = info.channels;
    if (channels <= 0 || info.sample_rate <= 0) {
        stb_vorbis_close(decoder);
        error = "invalid Vorbis identification header";
        return false;
    }

    // Decode in fixed-size chunks. This avoids relying on the stream length
    // metadata, which is absent in some Ogg files. The interleaved API returns
    // samples per channel and writes that many shorts for every channel.
    std::vector<short> interleaved;
    std::vector<short> chunk(static_cast<size_t>(4096) * static_cast<size_t>(channels));
    for (;;) {
        const int got = stb_vorbis_get_samples_short_interleaved(
            decoder, channels, chunk.data(), static_cast<int>(chunk.size()));
        if (got <= 0) break;
        interleaved.insert(interleaved.end(), chunk.begin(),
                           chunk.begin() + static_cast<size_t>(got) * static_cast<size_t>(channels));
    }
    stb_vorbis_close(decoder);

    if (interleaved.empty()) {
        error = "Ogg stream contained no decodable samples";
        return false;
    }

    // The engine mixer is mono. Downmix by averaging the channels with integer
    // arithmetic; with at most a handful of channels the sum cannot overflow.
    const size_t frameCount = interleaved.size() / static_cast<size_t>(channels);
    out.samples.resize(frameCount);
    for (size_t frame = 0; frame < frameCount; ++frame) {
        int sum = 0;
        for (int channel = 0; channel < channels; ++channel) {
            sum += interleaved[frame * static_cast<size_t>(channels) + static_cast<size_t>(channel)];
        }
        out.samples[frame] = static_cast<short>(sum / channels);
    }
    out.sampleRate = info.sample_rate;
    return true;
}

} // namespace ok
