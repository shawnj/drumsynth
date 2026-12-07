#pragma once

#include "Mixer.h"
#include "TrackFx.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace drumsynth
{

// The synth engines a track can use, and the voice that plays them. Plain C++
// so it can be unit tested; nothing here allocates or locks once a voice has
// been triggered, so the audio thread can own it.

// Values are stored in projects by id (see engineSpec), not by number, but
// keep the numbers stable anyway.
enum class EngineType : int
{
    kick = 0,
    snare = 1,
    hat = 2,
    tom = 3,
    clap = 4,
    cowbell = 5,
    rimshot = 6,
    clave = 7,
    shaker = 8,
    fm = 9,
    sub = 10
};

constexpr int kNumEngines = 11;
constexpr int kMaxParams = 6;

inline EngineType toEngineType (int value) noexcept
{
    return value >= 0 && value < kNumEngines ? static_cast<EngineType> (value) : EngineType::kick;
}

// How a parameter's value reads in the UI.
enum class ParamUnit
{
    hz,
    seconds,
    milliseconds,
    semitones,
    percent, // 0..1 shown as 0..100%
    count,   // a whole number
    ratio    // a frequency ratio, shown as x1.50
};

struct ParamSpec
{
    const char* id = "";     // stored in projects; never rename
    const char* name = "";   // knob caption
    float min = 0.0f, max = 1.0f, def = 0.0f;
    ParamUnit unit = ParamUnit::percent;
    bool logScale = false;   // knob travel is even per octave (or per doubling of time)
    const char* tooltip = "";
};

struct EngineSpec
{
    EngineType type = EngineType::kick;
    const char* id = "";     // stored in projects; never rename
    const char* name = "";
    int numParams = 0;
    std::array<ParamSpec, kMaxParams> params {};
};

using ParamValues = std::array<float, kMaxParams>;

inline const EngineSpec& engineSpec (EngineType type) noexcept
{
    using U = ParamUnit;
    static const std::array<EngineSpec, kNumEngines> specs {{
        { EngineType::kick, "kick", "Kick", 6, {{
            { "tune", "Tune", 30.0f, 150.0f, 50.0f, U::hz, true, "Pitch the kick settles on" },
            { "decay", "Decay", 0.05f, 2.0f, 0.45f, U::seconds, true, "How long the kick rings" },
            { "sweep", "Sweep", 0.0f, 48.0f, 24.0f, U::semitones, false, "How far above Tune the pitch starts" },
            { "sweepTime", "Sweep time", 2.0f, 200.0f, 35.0f, U::milliseconds, true, "How fast the pitch falls to Tune" },
            { "click", "Click", 0.0f, 1.0f, 0.3f, U::percent, false, "Level of the attack click" },
            { "drive", "Drive", 0.0f, 1.0f, 0.15f, U::percent, false, "Saturation" } }} },
        { EngineType::snare, "snare", "Snare", 6, {{
            { "tune", "Tune", 100.0f, 400.0f, 185.0f, U::hz, true, "Pitch of the drum body" },
            { "bodyDecay", "Body", 0.02f, 1.0f, 0.12f, U::seconds, true, "How long the drum body rings" },
            { "noiseDecay", "Snares", 0.03f, 1.5f, 0.22f, U::seconds, true, "How long the snare wires rattle" },
            { "tone", "Tone", 1000.0f, 16000.0f, 6000.0f, U::hz, true, "Brightness of the snare wires" },
            { "snappy", "Snappy", 0.0f, 1.0f, 0.65f, U::percent, false, "Snare wires against drum body" },
            { "drive", "Drive", 0.0f, 1.0f, 0.1f, U::percent, false, "Saturation" } }} },
        { EngineType::hat, "hat", "Hi-hat", 5, {{
            { "tune", "Tune", -12.0f, 12.0f, 0.0f, U::semitones, false, "Pitch of the metallic tones" },
            { "decay", "Decay", 0.01f, 2.0f, 0.05f, U::seconds, true, "Short for a closed hat, long for an open hat" },
            { "tone", "Tone", 2000.0f, 14000.0f, 8000.0f, U::hz, true, "Brightness" },
            { "metal", "Metal", 0.0f, 1.0f, 0.6f, U::percent, false, "Metallic tones against noise" },
            { "ring", "Ring", 0.0f, 1.0f, 0.3f, U::percent, false, "Resonance of the tone filter" } }} },
        { EngineType::tom, "tom", "Tom", 6, {{
            { "tune", "Tune", 50.0f, 500.0f, 140.0f, U::hz, true, "Pitch the tom settles on" },
            { "decay", "Decay", 0.05f, 2.0f, 0.4f, U::seconds, true, "How long the tom rings" },
            { "sweep", "Sweep", 0.0f, 24.0f, 7.0f, U::semitones, false, "How far above Tune the pitch starts" },
            { "sweepTime", "Sweep time", 5.0f, 300.0f, 60.0f, U::milliseconds, true, "How fast the pitch falls to Tune" },
            { "noise", "Noise", 0.0f, 1.0f, 0.15f, U::percent, false, "Level of the stick noise" },
            { "drive", "Drive", 0.0f, 1.0f, 0.0f, U::percent, false, "Saturation" } }} },
        { EngineType::clap, "clap", "Clap", 5, {{
            { "tone", "Tone", 400.0f, 5000.0f, 1200.0f, U::hz, true, "Centre of the clap's band of noise" },
            { "decay", "Decay", 0.05f, 1.5f, 0.25f, U::seconds, true, "Length of the tail after the claps" },
            { "spread", "Spread", 3.0f, 30.0f, 10.0f, U::milliseconds, false, "Time between the separate claps" },
            { "claps", "Claps", 1.0f, 6.0f, 4.0f, U::count, false, "How many hands clap" },
            { "ring", "Ring", 0.0f, 1.0f, 0.3f, U::percent, false, "Resonance of the band of noise" } }} },
        { EngineType::cowbell, "cowbell", "Cowbell", 5, {{
            { "tune", "Tune", 300.0f, 1200.0f, 540.0f, U::hz, true, "Pitch of the lower tone (the upper is a fifth or so above)" },
            { "decay", "Decay", 0.03f, 1.5f, 0.3f, U::seconds, true, "How long the bell rings" },
            { "tone", "Tone", 800.0f, 6000.0f, 2600.0f, U::hz, true, "Brightness" },
            { "snap", "Snap", 0.0f, 1.0f, 0.5f, U::percent, false, "Loud, quickly fading attack" },
            { "drive", "Drive", 0.0f, 1.0f, 0.0f, U::percent, false, "Saturation" } }} },
        { EngineType::rimshot, "rimshot", "Rimshot", 5, {{
            { "tune", "Tune", 200.0f, 1000.0f, 455.0f, U::hz, true, "Pitch of the lower ring (the upper is about two octaves up)" },
            { "decay", "Decay", 0.01f, 0.4f, 0.05f, U::seconds, true, "How long the rim rings" },
            { "tone", "Tone", 1000.0f, 14000.0f, 5000.0f, U::hz, true, "Brightness" },
            { "click", "Click", 0.0f, 1.0f, 0.5f, U::percent, false, "Level of the stick click" },
            { "drive", "Drive", 0.0f, 1.0f, 0.4f, U::percent, false, "Saturation, for a harder crack" } }} },
        { EngineType::clave, "clave", "Clave", 4, {{
            { "tune", "Tune", 1000.0f, 4000.0f, 2500.0f, U::hz, true, "Pitch of the wood" },
            { "decay", "Decay", 0.01f, 0.3f, 0.06f, U::seconds, true, "How long the wood rings" },
            { "click", "Click", 0.0f, 1.0f, 0.3f, U::percent, false, "Level of the attack click" },
            { "drive", "Drive", 0.0f, 1.0f, 0.0f, U::percent, false, "Saturation" } }} },
        { EngineType::shaker, "shaker", "Shaker", 4, {{
            { "tone", "Tone", 2000.0f, 14000.0f, 7000.0f, U::hz, true, "Centre of the band of noise" },
            { "attack", "Attack", 1.0f, 100.0f, 18.0f, U::milliseconds, true, "How long the shake takes to swell" },
            { "decay", "Decay", 0.02f, 1.0f, 0.1f, U::seconds, true, "How long the shake fades" },
            { "grain", "Grain", 0.0f, 1.0f, 0.4f, U::percent, false, "Smooth hiss against separate beads" } }} },
        { EngineType::fm, "fm", "FM perc", 6, {{
            { "tune", "Tune", 40.0f, 2000.0f, 180.0f, U::hz, true, "Pitch of the carrier" },
            { "ratio", "Ratio", 0.5f, 8.0f, 1.41f, U::ratio, true, "Modulator pitch against the carrier: whole numbers are tonal, others metallic" },
            { "amount", "FM", 0.0f, 1.0f, 0.5f, U::percent, false, "How much the modulator bends the carrier" },
            { "decay", "Decay", 0.02f, 2.0f, 0.35f, U::seconds, true, "How long the hit rings" },
            { "fmDecay", "FM decay", 0.005f, 1.0f, 0.06f, U::seconds, true, "How fast the FM fades, leaving a purer tone" },
            { "drive", "Drive", 0.0f, 1.0f, 0.0f, U::percent, false, "Saturation" } }} },
        { EngineType::sub, "sub", "808 sub", 6, {{
            { "tune", "Tune", 30.0f, 90.0f, 45.0f, U::hz, true, "Pitch the sub settles on" },
            { "decay", "Decay", 0.2f, 3.0f, 1.2f, U::seconds, true, "How long the sub booms" },
            { "sweep", "Sweep", 0.0f, 24.0f, 5.0f, U::semitones, false, "How far above Tune the pitch starts" },
            { "sweepTime", "Sweep time", 5.0f, 300.0f, 40.0f, U::milliseconds, true, "How fast the pitch falls to Tune" },
            { "drive", "Drive", 0.0f, 1.0f, 0.2f, U::percent, false, "Saturation, so the sub is heard on small speakers" },
            { "tone", "Tone", 100.0f, 4000.0f, 800.0f, U::hz, true, "Low-pass after the drive: lower is rounder" } }} },
    }};

    return specs[static_cast<std::size_t> (static_cast<int> (type))];
}

// Index of a parameter by id, or -1.
inline int paramIndex (EngineType type, const char* id) noexcept
{
    const auto& spec = engineSpec (type);
    for (int i = 0; i < spec.numParams; ++i)
        if (std::strcmp (spec.params[static_cast<std::size_t> (i)].id, id) == 0)
            return i;
    return -1;
}

// The engine whose id matches, or fallback.
inline EngineType engineFromId (const char* id, EngineType fallback = EngineType::kick) noexcept
{
    for (int i = 0; i < kNumEngines; ++i)
        if (std::strcmp (engineSpec (static_cast<EngineType> (i)).id, id) == 0)
            return static_cast<EngineType> (i);
    return fallback;
}

inline float clampParam (EngineType type, int index, float value) noexcept
{
    const auto& spec = engineSpec (type);
    if (index < 0 || index >= spec.numParams)
        return 0.0f;

    const auto& p = spec.params[static_cast<std::size_t> (index)];
    if (! std::isfinite (value))
        return p.def;
    value = std::clamp (value, p.min, p.max);
    return p.unit == ParamUnit::count ? std::round (value) : value;
}

inline ParamValues defaultParams (EngineType type) noexcept
{
    ParamValues values {};
    const auto& spec = engineSpec (type);
    for (int i = 0; i < spec.numParams; ++i)
        values[static_cast<std::size_t> (i)] = spec.params[static_cast<std::size_t> (i)].def;
    return values;
}

inline ParamValues clampParams (EngineType type, ParamValues values) noexcept
{
    for (int i = 0; i < kMaxParams; ++i)
        values[static_cast<std::size_t> (i)] = clampParam (type, i, values[static_cast<std::size_t> (i)]);
    return values;
}

struct TrackSound
{
    EngineType engine = EngineType::kick;
    ParamValues params = defaultParams (EngineType::kick);
};

// The kit a new project starts with: kick, snare, closed hat, open hat, tom, clap.
inline TrackSound defaultTrackSound (int track) noexcept
{
    constexpr EngineType kit[] { EngineType::kick, EngineType::snare, EngineType::hat,
                                 EngineType::hat, EngineType::tom, EngineType::clap };
    const auto type = kit[static_cast<std::size_t> (std::clamp (track, 0, 5))];
    TrackSound sound { type, defaultParams (type) };

    if (track == 3) // open hat
        sound.params[static_cast<std::size_t> (paramIndex (type, "decay"))] = 0.45f;

    return sound;
}

// Gain for a hit's velocity (0..1): a gentle square law, so soft hits are
// still heard. The same curve the sampler used.
inline float velocityGain (float velocity) noexcept
{
    const float v = std::clamp (std::isfinite (velocity) ? velocity : 1.0f, 0.0f, 1.0f);
    return v * v * 0.5f + v * 0.5f;
}

namespace detail
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

// Per-sample multiplier that takes an envelope from 1 down to -60 dB in `seconds`.
inline double decayCoeff (double seconds, double sampleRate) noexcept
{
    return std::pow (0.001, 1.0 / std::max (1.0, seconds * sampleRate));
}

// Mono state-variable filter (TPT, as in TrackFilter). Set once per hit.
struct Svf
{
    void set (double hz, double q, double sampleRate) noexcept
    {
        hz = std::clamp (hz, 10.0, sampleRate * 0.45);
        const double g = std::tan (kPi * hz / sampleRate);
        k = 1.0 / std::max (0.1, q);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void reset() noexcept { ic1 = ic2 = 0.0; }

    void process (double v0) noexcept
    {
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        low = v2;
        band = v1;
        high = v0 - k * v1 - v2;
    }

    double bandUnity() const noexcept { return k * band; } // unity gain at the centre

    double ic1 = 0.0, ic2 = 0.0, k = 1.414, a1 = 1.0, a2 = 0.0, a3 = 0.0;
    double low = 0.0, band = 0.0, high = 0.0;
};

// Soft saturation. 0 is clean; the curve blends in so there is no jump in level.
inline double drive (double x, double amount) noexcept
{
    if (amount <= 0.0)
        return x;
    const double k = 1.0 + amount * 9.0;
    return (1.0 - amount) * x + amount * std::tanh (k * x) / std::tanh (k);
}
} // namespace detail

// One hit of a drum engine. The parameters are read when it is triggered.
class DrumVoice
{
public:
    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        active = false;
    }

    void trigger (EngineType engineType, const ParamValues& values, float velocity) noexcept
    {
        type = engineType;
        p = clampParams (type, values);
        gain = velocityGain (velocity);
        frame = 0;
        maxFrames = static_cast<int64_t> (sampleRate * 6.0);
        fadeRemaining = -1;
        active = true;

        phases.fill (0.0);
        filterA.reset();
        filterB.reset();
        ampEnv = 1.0;
        auxEnv = 1.0;
        pitchEnv = 1.0;
        clapsLeft = 0;
        nextClapFrame = 0;
        tailStarted = false;

        const double sr = sampleRate;
        using detail::decayCoeff;

        switch (type)
        {
            case EngineType::kick:
                baseHz = p[0];
                ampCoeff = decayCoeff (p[1], sr);
                sweep = p[2];
                pitchCoeff = std::exp (-1.0 / (p[3] * 0.001 * sr));
                auxCoeff = decayCoeff (0.006, sr); // click
                filterA.set (1500.0, 0.7, sr);
                break;

            case EngineType::snare:
                baseHz = p[0];
                ampCoeff = decayCoeff (p[1], sr);
                auxCoeff = decayCoeff (p[2], sr);
                sweep = 4.0;
                pitchCoeff = std::exp (-1.0 / (0.012 * sr));
                filterA.set (p[3], 0.6, sr); // low-pass: brightness
                filterB.set (400.0, 0.6, sr); // high-pass: keep the wires thin
                break;

            case EngineType::hat:
            {
                constexpr double ratios[] { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
                const double scale = std::pow (2.0, static_cast<double> (p[0]) / 12.0);
                for (std::size_t i = 0; i < 6; ++i)
                    freqs[i] = ratios[i] * scale / sr;
                ampCoeff = decayCoeff (p[1], sr);
                filterA.set (p[2], 0.7 + static_cast<double> (p[4]) * 6.0, sr);
                filterB.set (p[2] * 0.6, 0.7, sr);
                break;
            }

            case EngineType::tom:
                baseHz = p[0];
                ampCoeff = decayCoeff (p[1], sr);
                sweep = p[2];
                pitchCoeff = std::exp (-1.0 / (p[3] * 0.001 * sr));
                auxCoeff = decayCoeff (0.05, sr); // stick noise
                filterA.set (2500.0, 0.7, sr);
                break;

            case EngineType::clap:
                filterA.set (p[0], 0.8 + static_cast<double> (p[4]) * 5.0, sr);
                ampCoeff = decayCoeff (p[1], sr);                  // tail
                clapInterval = std::max<int64_t> (1, static_cast<int64_t> (p[2] * 0.001 * sr));
                auxCoeff = decayCoeff (p[2] * 0.001 * 1.5, sr);    // each clap
                clapsLeft = static_cast<int> (p[3]);
                auxEnv = 0.0;
                ampEnv = 0.0;
                break;

            case EngineType::cowbell:
                freqs[0] = p[0] / sr;
                freqs[1] = p[0] * 1.4815 / sr;
                ampCoeff = decayCoeff (p[1], sr);
                auxCoeff = decayCoeff (0.05, sr); // snap
                filterA.set (p[2], 2.5, sr);
                break;

            case EngineType::rimshot:
                freqs[0] = p[0] / sr;
                freqs[1] = p[0] * 3.66 / sr; // the 808's two bridged-T rings sit about this far apart
                ampCoeff = decayCoeff (p[1], sr);
                auxCoeff = decayCoeff (0.004, sr); // click
                filterA.set (p[2], 0.7, sr);       // low-pass: brightness
                filterB.set (2500.0, 0.7, sr);     // high-pass for the click
                break;

            case EngineType::clave:
                freqs[0] = p[0] / sr;
                ampCoeff = decayCoeff (p[1], sr);
                auxCoeff = decayCoeff (0.002, sr); // click
                filterA.set (p[0] * 2.0, 1.5, sr); // click is band-passed above the pitch
                break;

            case EngineType::shaker:
                filterA.set (p[0], 1.2, sr);
                filterB.set (p[0] * 0.5, 0.7, sr); // high-pass: no rumble
                attackFrames = std::max<int64_t> (1, static_cast<int64_t> (p[1] * 0.001 * sr));
                ampCoeff = decayCoeff (p[2], sr);
                auxCoeff = decayCoeff (0.0015, sr); // each bead
                auxEnv = 0.0;
                break;

            case EngineType::fm:
                freqs[0] = p[0] / sr;
                freqs[1] = p[0] * p[1] / sr;
                ampCoeff = decayCoeff (p[3], sr);
                auxCoeff = decayCoeff (p[4], sr);
                break;

            case EngineType::sub:
                baseHz = p[0];
                ampCoeff = decayCoeff (p[1], sr);
                sweep = p[2];
                pitchCoeff = std::exp (-1.0 / (p[3] * 0.001 * sr));
                filterA.set (p[5], 0.7, sr);
                break;
        }
    }

    // Stop with a short fade so it does not click (a retrigger, mute or Stop).
    void stop() noexcept
    {
        if (active && fadeRemaining < 0)
            fadeRemaining = kFadeFrames;
    }

    void kill() noexcept { active = false; }
    bool isActive() const noexcept { return active; }

    // Frames since the hit started.
    int64_t getFramesPlayed() const noexcept { return frame; }

    // The next mono sample. 0 once the hit has died away.
    float next() noexcept
    {
        if (! active)
            return 0.0f;

        double out = 0.0;
        double level = 0.0; // loudest envelope still going, to tell when it has ended

        switch (type)
        {
            case EngineType::kick:   out = renderKick (level); break;
            case EngineType::snare:  out = renderSnare (level); break;
            case EngineType::hat:    out = renderHat (level); break;
            case EngineType::tom:    out = renderTom (level); break;
            case EngineType::clap:   out = renderClap (level); break;
            case EngineType::cowbell: out = renderCowbell (level); break;
            case EngineType::rimshot: out = renderRimshot (level); break;
            case EngineType::clave:   out = renderClave (level); break;
            case EngineType::shaker:  out = renderShaker (level); break;
            case EngineType::fm:      out = renderFm (level); break;
            case EngineType::sub:     out = renderSub (level); break;
        }

        float g = gain;
        if (fadeRemaining >= 0)
        {
            g *= static_cast<float> (fadeRemaining) / static_cast<float> (kFadeFrames);
            if (fadeRemaining-- == 0)
                active = false;
        }

        ++frame;
        if (level < kSilence || frame >= maxFrames)
            active = false;

        return static_cast<float> (out) * g;
    }

    static constexpr int kFadeFrames = 128;
    static constexpr double kSilence = 1.0e-4; // -80 dB

private:
    double noise() noexcept
    {
        // xorshift32: cheap, and the same every run, so tests are repeatable.
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<double> (rng) / 2147483648.0 - 1.0;
    }

    static double square (double phase) noexcept { return phase < 0.5 ? 1.0 : -1.0; }

    static void advance (double& phase, double increment) noexcept
    {
        phase += increment;
        phase -= std::floor (phase);
    }

    double sweptSine (double& level) noexcept
    {
        const double hz = baseHz * std::exp2 (sweep * pitchEnv / 12.0);
        pitchEnv *= pitchCoeff;
        const double s = std::sin (detail::kTwoPi * phases[0]);
        advance (phases[0], hz / sampleRate);
        const double body = s * ampEnv;
        level = std::max (level, ampEnv);
        ampEnv *= ampCoeff;
        return body;
    }

    double renderKick (double& level) noexcept
    {
        const double body = sweptSine (level);
        filterA.process (noise());
        const double click = filterA.high * auxEnv * static_cast<double> (p[4]) * 0.8;
        level = std::max (level, auxEnv * static_cast<double> (p[4]));
        auxEnv *= auxCoeff;
        return detail::drive (body + click, p[5]) * 0.9;
    }

    double renderSnare (double& level) noexcept
    {
        const double hz = baseHz * std::exp2 (sweep * pitchEnv / 12.0);
        pitchEnv *= pitchCoeff;
        const double body = (std::sin (detail::kTwoPi * phases[0]) * 0.65 + std::sin (detail::kTwoPi * phases[1]) * 0.35) * ampEnv;
        advance (phases[0], hz / sampleRate);
        advance (phases[1], hz * 1.5 / sampleRate);

        filterA.process (noise());
        filterB.process (filterA.low);
        const double wires = filterB.high * auxEnv * 1.6;

        const double snappy = p[4];
        level = std::max (ampEnv * (1.0 - 0.6 * snappy), auxEnv * snappy);
        ampEnv *= ampCoeff;
        auxEnv *= auxCoeff;
        return detail::drive (body * (1.0 - 0.6 * snappy) + wires * snappy, p[5]) * 0.8;
    }

    double renderHat (double& level) noexcept
    {
        double metal = 0.0;
        for (std::size_t i = 0; i < 6; ++i)
        {
            metal += square (phases[i]);
            advance (phases[i], freqs[i]);
        }
        metal /= 6.0;

        const double mix = p[3];
        filterA.process (metal * mix + noise() * (1.0 - mix));
        filterB.process (filterA.bandUnity());
        const double out = filterB.high * ampEnv * 3.6;
        level = ampEnv;
        ampEnv *= ampCoeff;
        return out;
    }

    double renderTom (double& level) noexcept
    {
        const double body = sweptSine (level);
        filterA.process (noise());
        const double stick = filterA.low * auxEnv * static_cast<double> (p[4]) * 0.8;
        level = std::max (level, auxEnv * static_cast<double> (p[4]));
        auxEnv *= auxCoeff;
        return detail::drive (body + stick, p[5]) * 0.9;
    }

    double renderClap (double& level) noexcept
    {
        // A few quick claps, a spread apart, then a decaying tail from the last.
        if (clapsLeft > 0 && frame >= nextClapFrame)
        {
            auxEnv = 1.0;
            nextClapFrame += clapInterval;
            if (--clapsLeft == 0)
            {
                tailStarted = true;
                ampEnv = 0.7;
            }
        }

        filterA.process (noise());
        const double env = std::max (auxEnv, ampEnv);
        level = tailStarted ? env : 1.0;
        auxEnv *= auxCoeff;
        if (tailStarted)
            ampEnv *= ampCoeff;
        return filterA.bandUnity() * env * 3.6;
    }

    double renderCowbell (double& level) noexcept
    {
        const double tone = (square (phases[0]) + square (phases[1])) * 0.5;
        advance (phases[0], freqs[0]);
        advance (phases[1], freqs[1]);
        filterA.process (tone);

        const double snap = p[3] * 0.7;
        const double env = ampEnv * (1.0 - snap) + auxEnv * snap;
        level = env;
        ampEnv *= ampCoeff;
        auxEnv *= auxCoeff;
        return detail::drive (filterA.bandUnity() * env * 1.2, p[4]);
    }

    double renderRimshot (double& level) noexcept
    {
        // Two rings far apart, a sharp click, and drive for the crack.
        const double ring = (std::sin (detail::kTwoPi * phases[0]) * 0.6 + std::sin (detail::kTwoPi * phases[1]) * 0.4) * ampEnv;
        advance (phases[0], freqs[0]);
        advance (phases[1], freqs[1]);

        filterB.process (noise());
        const double click = filterB.high * auxEnv * static_cast<double> (p[3]) * 1.5;
        level = std::max (ampEnv, auxEnv * static_cast<double> (p[3]));
        ampEnv *= ampCoeff;
        auxEnv *= auxCoeff;

        filterA.process (detail::drive ((ring + click) * 1.4, p[4]));
        return filterA.low * 0.8;
    }

    double renderClave (double& level) noexcept
    {
        // A short, pure ring with a band of click on top.
        const double ring = std::sin (detail::kTwoPi * phases[0]) * ampEnv;
        advance (phases[0], freqs[0]);

        filterA.process (noise());
        const double click = filterA.bandUnity() * auxEnv * static_cast<double> (p[2]) * 2.0;
        level = std::max (ampEnv, auxEnv * static_cast<double> (p[2]));
        ampEnv *= ampCoeff;
        auxEnv *= auxCoeff;
        return detail::drive (ring + click, p[3]) * 0.85;
    }

    double renderShaker (double& level) noexcept
    {
        // Noise that swells over the attack then fades; Grain breaks it into beads.
        double env;
        if (frame < attackFrames)
        {
            env = static_cast<double> (frame + 1) / static_cast<double> (attackFrames);
            level = 1.0;
        }
        else
        {
            env = ampEnv;
            level = ampEnv;
            ampEnv *= ampCoeff;
        }

        // A new bead now and then: about one every 2 ms on average.
        const double beadChance = 1.0 / (0.002 * sampleRate);
        if ((noise() + 1.0) * 0.5 < beadChance)
            auxEnv = 0.6 + 0.4 * std::abs (noise());
        const double grain = p[3];
        const double shape = (1.0 - grain) + grain * auxEnv * 2.2;
        auxEnv *= auxCoeff;

        filterA.process (noise());
        filterB.process (filterA.bandUnity());
        return filterB.high * env * shape * 1.2;
    }

    double renderFm (double& level) noexcept
    {
        // Two-operator FM: the modulator bends the carrier's phase, and its
        // depth fades faster than the hit, so the tone gets purer as it rings.
        const double index = static_cast<double> (p[2]) * 10.0 * auxEnv;
        const double mod = std::sin (detail::kTwoPi * phases[1]);
        const double out = std::sin (detail::kTwoPi * phases[0] + index * mod) * ampEnv;
        advance (phases[0], freqs[0]);
        advance (phases[1], freqs[1]);
        level = ampEnv;
        ampEnv *= ampCoeff;
        auxEnv *= auxCoeff;
        return detail::drive (out, p[5]) * 0.85;
    }

    double renderSub (double& level) noexcept
    {
        // A long sine that drops a little at the start, driven then rounded off.
        const double body = sweptSine (level);
        filterA.process (detail::drive (body, p[4]));
        return filterA.low * 0.9;
    }

    double sampleRate = 44100.0;
    EngineType type = EngineType::kick;
    ParamValues p {};
    float gain = 1.0f;
    bool active = false;
    int fadeRemaining = -1;
    int64_t frame = 0, maxFrames = 0;
    uint32_t rng = 0x9e3779b9u;

    std::array<double, 6> phases {}, freqs {};
    double baseHz = 50.0, sweep = 0.0;
    double ampEnv = 0.0, ampCoeff = 0.0;
    double auxEnv = 0.0, auxCoeff = 0.0;
    double pitchEnv = 0.0, pitchCoeff = 0.0;
    int clapsLeft = 0;
    int64_t clapInterval = 1, nextClapFrame = 0, attackFrames = 1;
    bool tailStarted = false;
    detail::Svf filterA, filterB;
};

// Where a track sends a copy of its sound (a reverb or delay bus), and how
// loud: the gain already includes the track's volume and pan (post-fader).
struct SendTarget
{
    GainRamp* gain = nullptr;
    float* bus[2] { nullptr, nullptr };
};

// A track's sound: two voices, so a new hit can start while the last one fades
// out over a few milliseconds instead of being cut with a click. The track's
// bitcrusher, filter and volume/pan follow, then any sends.
class DrumTrack
{
public:
    void prepare (double sampleRate) noexcept
    {
        for (auto& v : voices)
            v.prepare (sampleRate);
    }

    void trigger (EngineType type, const ParamValues& params, float velocity) noexcept
    {
        voices[current].stop();
        current ^= 1u;
        voices[current].kill();
        voices[current].trigger (type, params, velocity);
    }

    void stop() noexcept
    {
        for (auto& v : voices)
            v.stop();
    }

    void kill() noexcept
    {
        for (auto& v : voices)
            v.kill();
    }

    bool isActive() const noexcept { return voices[0].isActive() || voices[1].isActive(); }

    // Frames since the latest hit, or -1 when silent.
    int64_t getFramesPlayed() const noexcept
    {
        return voices[current].isActive() ? voices[current].getFramesPlayed() : -1;
    }

    // Adds numFrames to out[0..numOut) (mono, crushed, on both sides, then
    // filter and mix), and to each send's bus (frame i of out and of the buses
    // line up).
    void render (float* const* out, int numOut, int numFrames, GainRamp* mix = nullptr,
                 TrackFilter* filter = nullptr, Bitcrusher* crusher = nullptr,
                 const SendTarget* sends = nullptr, int numSends = 0) noexcept
    {
        if (! isActive())
            return;

        const bool crush = crusher != nullptr && crusher->isOn();

        for (int i = 0; i < numFrames; ++i)
        {
            float s = voices[0].next() + voices[1].next();
            if (crush)
                s = crusher->process (s);
            float frame[2] { s, s };

            if (filter != nullptr)
                filter->process (frame[0], frame[1]);

            const StereoGain g = mix != nullptr ? mix->next() : StereoGain {};
            for (int ch = 0; ch < numOut && ch < 2; ++ch)
                if (out[ch] != nullptr)
                    out[ch][i] += (ch == 0 ? g.left : g.right) * frame[ch];

            for (int sIndex = 0; sIndex < numSends; ++sIndex)
            {
                const auto& send = sends[sIndex];
                const StereoGain sg = send.gain != nullptr ? send.gain->next() : StereoGain {};
                if (send.bus[0] != nullptr)
                    send.bus[0][i] += sg.left * frame[0];
                if (send.bus[1] != nullptr)
                    send.bus[1][i] += sg.right * frame[1];
            }

            if (! isActive())
                return;
        }
    }

private:
    std::array<DrumVoice, 2> voices;
    std::size_t current = 0;
};

// One hit rendered on its own (mono), for the sound editor's picture of it and
// for tests. Stops when the hit dies away or after maxSeconds.
inline std::vector<float> renderHit (EngineType type, const ParamValues& params, double sampleRate,
                                     double maxSeconds = 3.0, float velocity = 1.0f)
{
    DrumVoice voice;
    voice.prepare (sampleRate);
    voice.trigger (type, params, velocity);

    std::vector<float> out;
    const auto limit = static_cast<std::size_t> (std::max (1.0, maxSeconds * sampleRate));
    out.reserve (std::min<std::size_t> (limit, static_cast<std::size_t> (sampleRate)));
    while (voice.isActive() && out.size() < limit)
        out.push_back (voice.next());
    return out;
}

} // namespace drumsynth
