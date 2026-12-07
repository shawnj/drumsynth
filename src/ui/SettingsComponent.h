#pragma once

#include "AppSettings.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <functional>

// Contents of the Settings window: audio output device, sample rate and buffer
// size (via JUCE's device selector), MIDI inputs, and the MIDI note that
// triggers each track.
class SettingsComponent final : public juce::Component
{
public:
    SettingsComponent (juce::AudioDeviceManager& deviceManager, AppSettings& settings);

    void resized() override;
    void paint (juce::Graphics& g) override;

    // Called after the MIDI mapping changes, so the engine can pick it up.
    std::function<void (const drumsynth::MidiMap&)> onMidiMapChanged;

    static constexpr int preferredWidth = 620;
    static constexpr int preferredHeight = 720;

private:
    void midiMapEdited();

    AppSettings& settings;

    juce::AudioDeviceSelectorComponent deviceSelector;

    juce::Label midiHeader { {}, "MIDI note mapping" };
    juce::Label channelLabel { {}, "Channel" };
    juce::ComboBox channelBox;
    std::array<juce::Label, drumsynth::kNumTracks> noteLabels;
    std::array<juce::ComboBox, drumsynth::kNumTracks> noteBoxes;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsComponent)
};
