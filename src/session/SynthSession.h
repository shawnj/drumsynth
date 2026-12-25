#pragma once

#include "MidiMap.h"
#include "PatternBars.h"
#include "Sequencer.h"
#include "engine/PatternExporter.h"
#include "engine/SynthEngine.h"
#include "project/Project.h"

#include <array>
#include <atomic>

// Everything one drum synth instance is playing: the engine, the step
// sequencer, and the state neither of them keeps (lane patterns, mute, solo,
// names and tempo as they were set).
//
// It has no UI, so a session can play, save and load without a window. The
// window shows a session and edits it through these setters, which pass each
// change on to the engine and the sequencer.
//
// Threads: any thread but the audio thread may call anything here; a host may
// save or restore a plugin from any of its threads. The audio thread uses
// engine, sequencer, and the functions marked real-time safe.
class SynthSession
{
public:
    struct Lane
    {
        drumsynth::NoteValue noteValue = drumsynth::NoteValue::sixteenth;
        int numSteps = 16;
        uint32_t stepMask = 0;
        juce::String name; // empty = default "Track N"
    };

    SynthSession();

    SynthEngine engine;             // sounds, volume, pan and effects live here
    drumsynth::Sequencer sequencer; // swing lives here

    Lane getLane (int track) const;
    void setPattern (int track, drumsynth::NoteValue noteValue, int numSteps, uint32_t stepMask);
    void setTrackName (int track, const juce::String& name);

    // The name to show: the track's own, or "Track N".
    juce::String getDisplayName (int track) const;

    double getBpm() const { return bpm.load(); }
    void setBpm (double newBpm); // real-time safe

    // Stopping also stops every sound that is playing.
    void setPlaying (bool shouldPlay);

    // Real-time safe.
    bool isMuted (int track) const { return muted[(size_t) track].load(); }
    bool isSoloed (int track) const { return soloed[(size_t) track].load(); }
    void setMuted (int track, bool shouldBeMuted);
    void setSoloed (int track, bool shouldBeSoloed);

    // Works out which lanes play from every lane's mute and solo. The setters
    // do this; a plugin also does it on every block, because its host may
    // change several of them at once from different threads. Real-time safe.
    void updateMuteSolo();

    // True when another track's solo leaves this one silent.
    bool isSilencedBySolo (int track) const;

    // True if there is anything a new project does not have: steps, names or sounds.
    bool hasContent() const;

    // Stops and goes back to a new project: the default kit, empty patterns.
    void reset();

    ProjectState capture() const;

    // Stops and replaces everything with state. The project file is forgotten.
    void apply (const ProjectState& state);

    // Goes up each time reset() or apply() replaces everything, so a window can
    // tell that it has to show the session again.
    int getGeneration() const { return generation.load(); }

    // A snapshot for the exporter.
    exporter::Pattern capturePattern() const;

    // The project file this was opened from or saved to; invalid = none.
    juce::File getProjectFile() const;
    void setProjectFile (const juce::File& file);

    // --- MIDI ----------------------------------------------------------------

    drumsynth::MidiMap getMidiMap() const; // real-time safe
    void setMidiMap (const drumsynth::MidiMap& map);

    // Tracks hit by a MIDI note since the last call, one bit each, for the
    // window's lights.
    void noteHit (int track) { noteHits.fetch_or (1u << (unsigned) track); } // real-time safe
    uint32_t takeNoteHits() { return noteHits.exchange (0); }

    // --- Output level --------------------------------------------------------

    // Keeps the highest peak until the window takes it. Real-time safe.
    void meterOutput (const float* const* channels, int numChannels, int numFrames);
    float takeOutputPeak() { return outputPeak.exchange (0.0f); }

private:
    void pushPattern (int track);
    bool anySoloed() const;

    juce::CriticalSection lock; // guards lanes and projectFile
    std::array<Lane, drumsynth::kNumTracks> lanes;
    juce::File projectFile;

    std::array<std::atomic<bool>, drumsynth::kNumTracks> muted {}, soloed {};
    std::atomic<double> bpm { 120.0 };
    std::atomic<int> generation { 0 };
    std::atomic<int> midiChannel { 0 };
    std::array<std::atomic<int>, drumsynth::kNumTracks> midiNotes {};
    std::atomic<uint32_t> noteHits { 0 };
    std::atomic<float> outputPeak { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthSession)
};
