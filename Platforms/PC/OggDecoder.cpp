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

    // Vorbis packets are padded to the encoder's block size. Loops have to wrap
    // on the exact sample count, so the trailing padding must be dropped: the
    // stream's granule position is the sample count the encoder was given.
    // Decoding still happens without relying on this metadata (some streams
    // carry none), but when it is present it is authoritative.
    const int declaredSamples = stb_vorbis_stream_length_in_samples(decoder);

    // Decode in fixed-size chunks. The interleaved API returns samples per
    // channel and writes that many shorts for every channel.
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
    size_t frameCount = interleaved.size() / static_cast<size_t>(channels);
    if (declaredSamples > 0 && static_cast<size_t>(declaredSamples) < frameCount) {
        frameCount = static_cast<size_t>(declaredSamples);
    }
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
