#pragma once

#include "DrumSynth.h"
#include "MidiMap.h"
#include "Mixer.h"
#include "SendFx.h"
#include "Timing.h"
#include "TrackFx.h"

#include <juce_core/juce_core.h>

#include <array>

// Everything a project saves. Plain data, so saving and loading can be tested
// without any UI.
struct TrackState
{
    drumsynth::TrackSound sound;       // engine and its parameter values
    drumsynth::NoteValue noteValue = drumsynth::NoteValue::sixteenth;
    int numSteps = 16;
    uint32_t stepMask = 0;
    double swing = drumsynth::kStraightSwing; // percent, 50 (straight) .. 75
    bool muted = false;
    bool soloed = false;
    float volumeDb = drumsynth::kDefaultVolumeDb;
    float pan = 0.0f;
    drumsynth::FilterType filterType = drumsynth::FilterType::off;
    float filterCutoff = drumsynth::kDefaultCutoffHz;
    float filterResonance = drumsynth::kDefaultResonance;
    float crushBits = drumsynth::kMaxCrushBits;   // max = off
    float crushRate = drumsynth::kMaxCrushRateHz; // max = off
    float reverbSend = 0.0f;
    float delaySend = 0.0f;
    juce::String name;                 // empty = default "Track N"
};

struct ProjectState
{
    ProjectState()
    {
        for (int i = 0; i < drumsynth::kNumTracks; ++i)
            tracks[(size_t) i].sound = drumsynth::defaultTrackSound (i);
    }

    double bpm = 120.0;
    std::array<TrackState, drumsynth::kNumTracks> tracks;
    drumsynth::SendFxSettings effects; // the shared reverb and delay
};

// A project is one JSON file, "<name>.drumsynth". There are no samples to
// carry along, so the file is all there is.
namespace project
{
constexpr const char* extension = ".drumsynth";
// 2 added the rimshot, clave, shaker, FM and 808 sub engines, the
// bitcrusher, and the reverb and delay. Version 1 files still load (with no
// crush and no sends). Older apps refuse version 2 files, rather than
// silently swapping a new engine for their default.
constexpr int formatVersion = 2;

// Saves state to file (its folder is created if needed). Returns an error
// message, or empty on success.
juce::String save (const ProjectState& state, const juce::File& file);

// Loads a project file. Anything missing or out of range falls back to the
// default kit and settings. Returns an error message, or empty on success.
juce::String load (const juce::File& file, ProjectState& state);

// The contents of a project file as a var, and the reverse. fromVar returns an
// error message, or empty on success.
juce::var toVar (const ProjectState& state);
juce::String fromVar (const juce::var& root, ProjectState& state);

// Makes sure a chosen path ends in ".drumsynth".
juce::File withExtension (const juce::File& chosen);

// Track names: one line, trimmed, at most maxTrackNameLength characters.
// An empty name shows as the default "Track N".
constexpr int maxTrackNameLength = 32;
juce::String cleanTrackName (const juce::String& name);
juce::String displayTrackName (int track, const juce::String& name);

// The name to store for a track: cleaned, or empty when it is just the default.
juce::String customTrackName (int track, const juce::String& name);
} // namespace project
