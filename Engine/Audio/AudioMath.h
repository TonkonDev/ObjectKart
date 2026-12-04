#pragma once

#include "Core/Types.h"
#include "Math/Math.h"

namespace ok {

// Peak level the mix bus is allowed to reach before soft saturation starts.
// The remaining 10% is headroom for the limiter curve, not usable volume.
constexpr f32 kAudioSoftKnee = 0.72f;

struct LoudnessInfo {
    f32 rms = 0.0f;
    f32 peak = 0.0f;
    f32 gain = 1.0f;
};

// Perceived loudness (not peak) matching: every decoded buffer is scaled once,
// at load time, so a scream of tyre noise and a quiet engine loop leave the
// loader at a comparable RMS. Gameplay volumes then mean the same thing for
// every file instead of depending on how hot the recording was mastered.
// Peak is still respected so a transient-heavy file cannot be pushed into the
// ceiling just because it has a low average level.
inline LoudnessInfo measureLoudness(const s16* samples, size_t count, f32 targetRms = 0.16f,
                                    f32 peakCeiling = 0.82f, f32 minGain = 0.15f,
                                    f32 maxGain = 4.0f)
{
    LoudnessInfo info;
    if (!samples || count == 0) return info;

    f64 sumSquares = 0.0;
    f32 peak = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        const f32 value = static_cast<f32>(samples[i]) * (1.0f / 32768.0f);
        sumSquares += static_cast<f64>(value) * value;
        peak = maxf(peak, std::fabs(value));
    }

    info.peak = peak;
    info.rms = static_cast<f32>(std::sqrt(sumSquares / static_cast<f64>(count)));

    f32 gain = info.rms > 1e-5f ? targetRms / info.rms : 1.0f;
    gain = clampf(gain, minGain, maxGain);
    if (peak > 1e-5f && peak * gain > peakCeiling) gain = peakCeiling / peak;
    info.gain = maxf(gain, 0.0f);
    return info;
}

// Equal-power pan law: the two gains always sum to constant power, so moving a
// kart from left to right does not make it dip in the middle.
inline void equalPowerPan(f32 pan, f32& left, f32& right)
{
    const f32 position = clampf(pan, -1.0f, 1.0f) * 0.5f + 0.5f;
    const f32 angle = position * (PI * 0.5f);
    left = std::cos(angle);
    right = std::sin(angle);
}

// Cheap peak protection. Below the knee the signal is untouched, above it the
// curve bends smoothly toward 1.0 instead of clamping into a square wave.
inline f32 softClip(f32 sample)
{
    const f32 range = 1.0f - kAudioSoftKnee;
    if (sample > kAudioSoftKnee) {
        const f32 over = (sample - kAudioSoftKnee) / range;
        return kAudioSoftKnee + range * (over / (1.0f + over));
    }
    if (sample < -kAudioSoftKnee) {
        const f32 over = (-sample - kAudioSoftKnee) / range;
        return -(kAudioSoftKnee + range * (over / (1.0f + over)));
    }
    return sample;
}

// One-pole low-pass coefficient for a cutoff in Hz at a sample rate. Used to
// take the hard edge off tyre and distant-engine loops without a filter chain.
inline f32 onePoleCoef(f32 cutoffHz, f32 sampleRate)
{
    if (sampleRate <= 0.0f || cutoffHz <= 0.0f) return 1.0f;
    const f32 value = 1.0f - std::exp(-TAU * cutoffHz / sampleRate);
    return clampf(value, 0.001f, 1.0f);
}

} // namespace ok
