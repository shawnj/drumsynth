#pragma once

#include "DrumSynth.h"
#include "Mixer.h"
#include "Timing.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>

// How the controls travel and read, shared by the knobs in the window and the
// parameters a plugin's host sees.
namespace paramformat
{
inline juce::String formatHz (double hz)
{
    return hz >= 1000.0 ? juce::String (hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz"
                        : juce::String (juce::roundToInt (hz)) + " Hz";
}

inline juce::String formatPercent (double value) { return juce::String (juce::roundToInt (value * 100.0)) + "%"; }

inline juce::String formatValue (const drumsynth::ParamSpec& spec, double value)
{
    using U = drumsynth::ParamUnit;
    switch (spec.unit)
    {
        case U::hz: return formatHz (value);
        case U::seconds:
            return value < 1.0 ? juce::String (juce::roundToInt (value * 1000.0)) + " ms"
                               : juce::String (value, 2) + " s";
        case U::milliseconds: return juce::String (value, value < 10.0 ? 1 : 0) + " ms";
        case U::semitones:
        {
            const auto rounded = std::round (value * 10.0) / 10.0;
            return (rounded > 0.0 ? "+" : "") + juce::String (rounded, std::abs (rounded - std::round (rounded)) < 0.05 ? 0 : 1) + " st";
        }
        case U::percent: return formatPercent (value);
        case U::count: return juce::String (juce::roundToInt (value));
        case U::ratio: return "x" + juce::String (value, 2);
    }
    return juce::String (value, 2);
}

// The other way round, for a value typed into the host. A number without a
// unit is taken in the unit the control shows.
inline float parseValue (const drumsynth::ParamSpec& spec, const juce::String& text)
{
    using U = drumsynth::ParamUnit;
    const auto t = text.trim().toLowerCase();
    const float number = t.trimCharactersAtStart ("x").getFloatValue();
    switch (spec.unit)
    {
        case U::hz: return number * (t.containsChar ('k') ? 1000.0f : 1.0f);
        case U::seconds: return number * (t.endsWith ("ms") ? 0.001f : 1.0f);
        case U::milliseconds: return number * (t.endsWithChar ('s') && ! t.endsWith ("ms") ? 1000.0f : 1.0f);
        case U::percent: return number / 100.0f;
        case U::semitones:
        case U::count:
        case U::ratio: return number;
    }
    return number;
}

// Knob travel for a parameter: even per octave for log parameters.
template <typename Value>
juce::NormalisableRange<Value> rangeFor (const drumsynth::ParamSpec& spec)
{
    const auto lo = (Value) spec.min, hi = (Value) spec.max;

    if (spec.unit == drumsynth::ParamUnit::count)
        return { lo, hi, (Value) 1 };

    if (spec.logScale)
        return { lo, hi,
                 [] (Value from, Value to, Value p) { return from * std::pow (to / from, p); },
                 [] (Value from, Value to, Value v) { return std::log (v / from) / std::log (to / from); },
                 [] (Value from, Value to, Value v) { return juce::jlimit (from, to, v); } };

    return { lo, hi };
}

// --- The controls every track has, whatever its engine ------------------------

inline drumsynth::ParamSpec logHzSpec (float min, float max, float def)
{
    drumsynth::ParamSpec spec;
    spec.min = min;
    spec.max = max;
    spec.def = def;
    spec.unit = drumsynth::ParamUnit::hz;
    spec.logScale = true;
    return spec;
}

inline drumsynth::ParamSpec cutoffSpec()
{
    return logHzSpec (drumsynth::kMinCutoffHz, drumsynth::kMaxCutoffHz, drumsynth::kDefaultCutoffHz);
}

inline drumsynth::ParamSpec crushRateSpec()
{
    return logHzSpec (drumsynth::kMinCrushRateHz, drumsynth::kMaxCrushRateHz, drumsynth::kMaxCrushRateHz);
}

inline juce::String formatCrushBits (double bits)
{
    return bits >= drumsynth::kMaxCrushBits ? juce::String ("Off") : juce::String (bits, 1) + " bit";
}

inline juce::String formatCrushRate (double hz)
{
    return hz >= drumsynth::kMaxCrushRateHz * 0.999 ? juce::String ("Off") : formatHz (hz);
}

inline juce::String formatVolume (double db)
{
    return db <= drumsynth::kMinVolumeDb ? juce::String ("-inf dB")
                                         : (db > 0.0 ? "+" : "") + juce::String (db, 1) + " dB";
}

inline juce::String formatPan (double pan)
{
    const int amount = juce::roundToInt (std::abs (pan) * 100.0);
    return amount == 0 ? juce::String ("C") : (pan < 0.0 ? "L" : "R") + juce::String (amount);
}

inline juce::String formatSwing (double swing)
{
    const int percent = juce::roundToInt (swing);
    return percent <= (int) drumsynth::kStraightSwing ? juce::String ("Straight") : juce::String (percent) + "%";
}

// The names of the filter types, by number.
inline juce::StringArray filterTypeNames() { return { "Off", "Low-pass", "High-pass", "Band-pass" }; }
} // namespace paramformat
