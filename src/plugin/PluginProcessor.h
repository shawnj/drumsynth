#pragma once

#include "AppSettings.h"
#include "SynthParameter.h"
#include "session/SynthSession.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <vector>

// The drum synth as a plugin instrument. The host supplies the transport, tempo
// and MIDI, and stores the whole session in its project.
class DrumSynthProcessor final : public juce::AudioProcessor,
                                 private juce::AsyncUpdater
{
public:
    DrumSynthProcessor();
    ~DrumSynthProcessor() override;

    SynthSession session;
    AppSettings settings { "DrumSynth Plugin" }; // export choices, shared by all instances

    // Sends a track to its own output instead of the main mix. If the host
    // does not use that output, the track stays in the mix.
    bool hasOwnOutput (int track) const { return ownOutput[(size_t) track].load(); }
    void setOwnOutput (int track, bool own) { ownOutput[(size_t) track] = own; }

    // Tells the host what was edited in the window, so it can record the
    // automation and knows that its project has changed. The window calls this
    // from its timer, and once more when it closes.
    void tellHostAboutEdits (bool closing = false);

    // Size of the window, kept with the project.
    std::atomic<int> editorWidth { 0 };

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    void reset() override { session.engine.stopAll(); }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "DrumSynth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    // The lanes play without any input, so the host must never put the plugin
    // to sleep because nothing is coming in.
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destination) override;
    void setStateInformation (const void* data, int size) override;

private:
    using Events = std::array<drumsynth::StepEvent, 512>;
    using Engines = std::array<drumsynth::EngineType, drumsynth::kNumTracks>;

    static BusesProperties makeBuses();
    void addParameters();
    drumsynth::HostPosition readHostPosition();
    int addMidi (const juce::MidiBuffer& midi, Events& events, int count, int numFrames);
    juce::var stateToVar (const ProjectState& state) const;
    juce::String describeUnautomatedState() const;
    Engines getEngines() const;
    void tellHostAboutKnobNames();
    void handleAsyncUpdate() override { tellHostAboutKnobNames(); }

    std::vector<SynthParameter*> parameters; // owned by the AudioProcessor
    std::array<std::atomic<bool>, drumsynth::kNumTracks> ownOutput {};
    std::atomic<bool> restoring { false }; // a state is being restored
    std::atomic<bool> restored { false };  // one was, since the last check for edits

    // Audio thread only.
    bool wasPlaying = false;

    // Message thread only.
    juce::String knownState;
    Engines knownEngines {};
    int ticksSinceStateCheck = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumSynthProcessor)
};
