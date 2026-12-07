#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace drumsynth
{

// The shared send effects: one reverb and one delay that every track can send
// to, each with a per-track send level. Plain C++ so they can be unit tested.
//
// prepare() allocates, so call it before audio starts. Everything else is
// for the audio thread and never allocates or locks.

// --- Settings ----------------------------------------------------------------

// Delay time as a note length, so it follows the tempo, shortest first. Stored in projects
// by id (see delaySyncId), not by number, but keep the numbers stable anyway.
enum class DelaySync : int
{
    d32 = 0,
    d16t,
    d16,
    d8t,
    d16d,
    d8,
    d4t,
    d8d,
    d4,
    d4d,
    d2
};

constexpr int kNumDelaySyncs = 11;

struct DelaySyncSpec
{
    DelaySync sync;
    const char* id;    // stored in projects; never rename
    const char* name;  // menu text
    double quarters;   // length in quarter notes
};

inline const DelaySyncSpec& delaySyncSpec (DelaySync sync) noexcept
{
    static const std::array<DelaySyncSpec, kNumDelaySyncs> specs {{
        { DelaySync::d32, "1/32", "1/32", 0.125 },
        { DelaySync::d16t, "1/16t", "1/16 triplet", 1.0 / 6.0 },
        { DelaySync::d16, "1/16", "1/16", 0.25 },
        { DelaySync::d8t, "1/8t", "1/8 triplet", 1.0 / 3.0 },
        { DelaySync::d16d, "1/16d", "1/16 dotted", 0.375 },
        { DelaySync::d8, "1/8", "1/8", 0.5 },
        { DelaySync::d4t, "1/4t", "1/4 triplet", 2.0 / 3.0 },
        { DelaySync::d8d, "1/8d", "1/8 dotted", 0.75 },
        { DelaySync::d4, "1/4", "1/4", 1.0 },
        { DelaySync::d4d, "1/4d", "1/4 dotted", 1.5 },
        { DelaySync::d2, "1/2", "1/2", 2.0 },
    }};
    const int i = static_cast<int> (sync);
    return specs[static_cast<std::size_t> (i >= 0 && i < kNumDelaySyncs ? i : static_cast<int> (DelaySync::d8d))];
}

inline DelaySync toDelaySync (int value) noexcept
{
    return value >= 0 && value < kNumDelaySyncs ? static_cast<DelaySync> (value) : DelaySync::d8d;
}

inline DelaySync delaySyncFromId (const char* id, DelaySync fallback = DelaySync::d8d) noexcept
{
    for (int i = 0; i < kNumDelaySyncs; ++i)
        if (std::strcmp (delaySyncSpec (static_cast<DelaySync> (i)).id, id) == 0)
            return static_cast<DelaySync> (i);
    return fallback;
}

// Longest delay the delay line holds. A half note at 60 BPM is 2 s; slower
// tempos with long notes are capped here.
constexpr double kMaxDelaySeconds = 4.0;

inline double delaySeconds (DelaySync sync, double bpm) noexcept
{
    const double safeBpm = std::isfinite (bpm) && bpm > 1.0 ? bpm : 120.0;
    return std::min (kMaxDelaySeconds, delaySyncSpec (sync).quarters * 60.0 / safeBpm);
}

constexpr float kMaxDelayFeedback = 0.95f;

inline float clampUnit (float v, float fallback) noexcept
{
    return std::isfinite (v) ? std::clamp (v, 0.0f, 1.0f) : fallback;
}

// The settings shared by the whole project. Every value but the delay time
// is 0..1.
struct SendFxSettings
{
    float reverbSize = 0.6f;    // room size (decay length)
    float reverbTone = 0.6f;    // 0 dark .. 1 bright
    float reverbLevel = 0.8f;   // return level
    DelaySync delayTime = DelaySync::d8d;
    float delayFeedback = 0.35f; // 0 .. kMaxDelayFeedback
    float delayTone = 0.6f;     // 0 dark .. 1 bright repeats
    float delayLevel = 0.8f;    // return level

    bool operator== (const SendFxSettings&) const = default;
};

inline SendFxSettings clampSendFx (SendFxSettings s) noexcept
{
    const SendFxSettings d;
    s.reverbSize = clampUnit (s.reverbSize, d.reverbSize);
    s.reverbTone = clampUnit (s.reverbTone, d.reverbTone);
    s.reverbLevel = clampUnit (s.reverbLevel, d.reverbLevel);
    s.delayTime = toDelaySync (static_cast<int> (s.delayTime));
    s.delayFeedback = std::min (kMaxDelayFeedback, clampUnit (s.delayFeedback, d.delayFeedback));
    s.delayTone = clampUnit (s.delayTone, d.delayTone);
    s.delayLevel = clampUnit (s.delayLevel, d.delayLevel);
    return s;
}

// A track's send level, 0..1.
inline float clampSend (float v) noexcept { return clampUnit (v, 0.0f); }

namespace detail
{
constexpr double kTwoPiSend = 6.28318530717958647692;

// Below this a tail is treated as finished (-100 dB).
constexpr float kTailSilence = 1.0e-5f;

inline bool nonZero (float x) noexcept { return std::abs (x) > 0.0f; }

inline float flushDenormal (float x) noexcept
{
    return std::abs (x) < 1.0e-20f ? 0.0f : x;
}

// One-pole smoothing towards a target, so knob moves do not click.
struct Smoothed
{
    void prepare (double sampleRate, double seconds) noexcept
    {
        coeff = 1.0 - std::exp (-1.0 / (sampleRate * seconds));
        current = target;
    }

    double next() noexcept
    {
        current += (target - current) * coeff;
        return current;
    }

    double target = 0.0, current = 0.0, coeff = 1.0;
};
} // namespace detail

// --- Reverb --------------------------------------------------------------------

// A Schroeder/Moorer reverb in the Freeverb layout: eight damped comb filters
// in parallel, then four allpasses in series, per side. The right side's
// delays are a little longer, for width. Takes a stereo bus and replaces it
// with the wet signal (no dry).
class Reverb
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        const double scale = sampleRate / 44100.0;
        constexpr double combTunings[kCombs] { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        constexpr double allpassTunings[kAllpasses] { 556, 441, 341, 225 };
        constexpr double stereoSpread = 23.0;

        longestComb = 0;
        for (std::size_t side = 0; side < 2; ++side)
        {
            const double spread = static_cast<double> (side) * stereoSpread;
            for (std::size_t i = 0; i < kCombs; ++i)
            {
                const auto len = static_cast<std::size_t> ((combTunings[i] + spread) * scale);
                auto& c = combs[side][i];
                c.buffer.assign (std::max<std::size_t> (1, len), 0.0f);
                c.index = 0;
                c.store = 0.0f;
                longestComb = std::max (longestComb, static_cast<int> (len));
            }
            for (std::size_t i = 0; i < kAllpasses; ++i)
            {
                const auto len = static_cast<std::size_t> ((allpassTunings[i] + spread) * scale);
                auto& a = allpasses[side][i];
                a.buffer.assign (std::max<std::size_t> (1, len), 0.0f);
                a.index = 0;
            }
        }

        feedback.prepare (sampleRate, 0.05);
        damping.prepare (sampleRate, 0.05);
        quietFrames = 1 << 30;
        cleared = true;
    }

    void setParameters (float size, float tone) noexcept
    {
        // Freeverb's ranges: feedback 0.7..0.98, damping 0..0.4 per sample at 44.1 kHz.
        feedback.target = 0.7 + 0.28 * static_cast<double> (clampUnit (size, 0.6f));
        const double damp44 = 0.4 * (1.0 - static_cast<double> (clampUnit (tone, 0.6f)));
        // Keep the damping's corner frequency the same at any sample rate.
        damping.target = 1.0 - std::pow (1.0 - damp44, 44100.0 / sampleRate);
    }

    // True while the tail is still sounding (or the bus has input).
    bool isActive() const noexcept { return quietFrames < 2 * longestComb; }

    void clear() noexcept
    {
        for (auto& side : combs)
            for (auto& c : side)
            {
                std::fill (c.buffer.begin(), c.buffer.end(), 0.0f);
                c.store = 0.0f;
            }
        for (auto& side : allpasses)
            for (auto& a : side)
                std::fill (a.buffer.begin(), a.buffer.end(), 0.0f);
        quietFrames = 1 << 30;
        cleared = true;
    }

    // In place: the bus in, the wet reverb out.
    void process (float* left, float* right, int numFrames) noexcept
    {
        bool hasInput = false;
        for (int i = 0; i < numFrames && ! hasInput; ++i)
            hasInput = detail::nonZero (left[i]) || detail::nonZero (right[i]);

        if (! hasInput && ! isActive())
        {
            // Finished: clear what is left (far below hearing) once, then skip the work.
            if (! cleared)
                clear();
            std::fill (left, left + numFrames, 0.0f);
            std::fill (right, right + numFrames, 0.0f);
            return;
        }

        cleared = false;
        for (int i = 0; i < numFrames; ++i)
        {
            const float fb = static_cast<float> (feedback.next());
            const float damp = static_cast<float> (damping.next());
            const float input = (left[i] + right[i]) * kInputGain;

            float out[2];
            for (std::size_t side = 0; side < 2; ++side)
            {
                float sum = 0.0f;
                for (auto& c : combs[side])
                    sum += c.process (input, fb, damp);
                for (auto& a : allpasses[side])
                    sum = a.process (sum);
                out[side] = sum;
            }

            left[i] = out[0];
            right[i] = out[1];

            if (detail::nonZero (input) || std::abs (out[0]) > detail::kTailSilence || std::abs (out[1]) > detail::kTailSilence)
                quietFrames = 0;
            else if (quietFrames < (1 << 30))
                ++quietFrames;
        }
    }

private:
    static constexpr std::size_t kCombs = 8, kAllpasses = 4;
    static constexpr float kInputGain = 0.015f * 1.5f; // Freeverb's fixed gain, a little hotter for drums

    struct Comb
    {
        float process (float input, float fb, float damp) noexcept
        {
            const float out = buffer[index];
            store = detail::flushDenormal (out * (1.0f - damp) + store * damp);
            buffer[index] = detail::flushDenormal (input + store * fb);
            if (++index >= buffer.size())
                index = 0;
            return out;
        }

        std::vector<float> buffer;
        std::size_t index = 0;
        float store = 0.0f;
    };

    struct Allpass
    {
        float process (float input) noexcept
        {
            const float delayed = buffer[index];
            buffer[index] = detail::flushDenormal (input + delayed * 0.5f);
            if (++index >= buffer.size())
                index = 0;
            return delayed - input;
        }

        std::vector<float> buffer;
        std::size_t index = 0;
    };

    double sampleRate = 44100.0;
    std::array<std::array<Comb, kCombs>, 2> combs;
    std::array<std::array<Allpass, kAllpasses>, 2> allpasses;
    detail::Smoothed feedback, damping;
    int longestComb = 0;
    int quietFrames = 1 << 30;
    bool cleared = true;
};

// --- Delay ---------------------------------------------------------------------

// A stereo tempo-synced delay. The repeats pass through a low-pass (Tone) on
// the way round, so each echo is a little darker. When the time changes (a
// new note length or tempo) the read point glides there rather than jumping,
// so it does not click. Takes a stereo bus and replaces it with the echoes
// (no dry).
class StereoDelay
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        const auto len = static_cast<std::size_t> (kMaxDelaySeconds * sampleRate) + 4;
        for (auto& b : buffers)
            b.assign (len, 0.0f);
        writeIndex = 0;
        lowState = { 0.0f, 0.0f };
        delayFrames.prepare (sampleRate, 0.08);
        delayFrames.current = delayFrames.target;
        fb.prepare (sampleRate, 0.05);
        toneCoeff.prepare (sampleRate, 0.05);
        quietFrames = 1 << 30;
        cleared = true;
    }

    void setParameters (double seconds, float feedback, float tone) noexcept
    {
        const double maxFrames = static_cast<double> (buffers[0].size()) - 4.0;
        delayFrames.target = std::clamp (seconds * sampleRate, 1.0, std::max (1.0, maxFrames));
        fb.target = static_cast<double> (std::min (kMaxDelayFeedback, clampUnit (feedback, 0.35f)));
        // Tone 0 = 1 kHz, 1 = 16 kHz corner on the repeats.
        const double hz = 1000.0 * std::pow (16.0, static_cast<double> (clampUnit (tone, 0.6f)));
        toneCoeff.target = 1.0 - std::exp (-detail::kTwoPiSend * std::min (hz, sampleRate * 0.45) / sampleRate);
    }

    // Jump straight to the new time (e.g. before playback starts).
    void snap() noexcept
    {
        delayFrames.current = delayFrames.target;
        fb.current = fb.target;
        toneCoeff.current = toneCoeff.target;
    }

    double getDelayFrames() const noexcept { return delayFrames.current; }

    bool isActive() const noexcept { return quietFrames < static_cast<int> (delayFrames.current) + 64; }

    void clear() noexcept
    {
        for (auto& b : buffers)
            std::fill (b.begin(), b.end(), 0.0f);
        lowState = { 0.0f, 0.0f };
        quietFrames = 1 << 30;
        cleared = true;
    }

    // In place: the bus in, the echoes out.
    void process (float* left, float* right, int numFrames) noexcept
    {
        if (buffers[0].empty())
            return;

        bool hasInput = false;
        for (int i = 0; i < numFrames && ! hasInput; ++i)
            hasInput = detail::nonZero (left[i]) || detail::nonZero (right[i]);

        if (! hasInput && ! isActive())
        {
            // Nothing in the line: keep the glide going so the time is right
            // when the next sound arrives, but skip the work.
            // Clear what is left once, so a longer time later cannot read old echoes.
            if (! cleared)
                clear();
            for (int i = 0; i < numFrames; ++i)
                delayFrames.next();
            std::fill (left, left + numFrames, 0.0f);
            std::fill (right, right + numFrames, 0.0f);
            return;
        }

        cleared = false;

        const auto size = buffers[0].size();
        float* io[2] { left, right };

        for (int i = 0; i < numFrames; ++i)
        {
            const double d = delayFrames.next();
            const float feedback = static_cast<float> (fb.next());
            const float tone = static_cast<float> (toneCoeff.next());

            // Read with linear interpolation, d frames behind the write point.
            double readPos = static_cast<double> (writeIndex) - d;
            if (readPos < 0.0)
                readPos += static_cast<double> (size);
            const auto i0 = static_cast<std::size_t> (readPos);
            const auto i1 = i0 + 1 < size ? i0 + 1 : 0;
            const float frac = static_cast<float> (readPos - static_cast<double> (i0));

            bool loud = false;
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto& b = buffers[(std::size_t) ch];
                const float echo = b[i0] + (b[i1] - b[i0]) * frac;
                auto& low = lowState[(std::size_t) ch];
                low = detail::flushDenormal (low + (echo - low) * tone);

                const float in = io[ch][i];
                loud = loud || detail::nonZero (in) || std::abs (low) > detail::kTailSilence;
                buffers[(std::size_t) ch][writeIndex] = detail::flushDenormal (in + low * feedback);
                io[ch][i] = low;
            }

            if (++writeIndex >= size)
                writeIndex = 0;

            if (loud)
                quietFrames = 0;
            else if (quietFrames < (1 << 30))
                ++quietFrames;
        }
    }

private:
    double sampleRate = 44100.0;
    std::array<std::vector<float>, 2> buffers;
    std::size_t writeIndex = 0;
    std::array<float, 2> lowState { 0.0f, 0.0f };
    detail::Smoothed delayFrames, fb, toneCoeff;
    int quietFrames = 1 << 30;
    bool cleared = true;
};

} // namespace drumsynth
