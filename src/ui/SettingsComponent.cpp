#include "SettingsComponent.h"

SettingsComponent::SettingsComponent (juce::AudioDeviceManager& dm, AppSettings& s)
    : settings (s),
      deviceSelector (dm,
                      0, 0,  // no audio input
                      2, 2,  // output channels: stereo
                      true,  // show MIDI inputs
                      false, // no MIDI output
                      true,  // show channels as stereo pairs
                      false), // always show sample rate and buffer size
      midiMapEditor (s.getMidiMap())
{
    addAndMakeVisible (deviceSelector);

    midiMapEditor.onChange = [this] (const drumsynth::MidiMap& map)
    {
        settings.setMidiMap (map);
        if (onMidiMapChanged)
            onMidiMapChanged (map);
    };
    addAndMakeVisible (midiMapEditor);
}

void SettingsComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void SettingsComponent::resized()
{
    auto area = getLocalBounds().reduced (12);

    // The device selector sizes itself to its content; give it what remains
    // after the MIDI mapping below.
    constexpr int gap = 12;
    deviceSelector.setBounds (area.removeFromTop (juce::jmax (260, area.getHeight() - MidiMapEditor::preferredHeight - gap)));
    area.removeFromTop (gap);
    midiMapEditor.setBounds (area.removeFromTop (MidiMapEditor::preferredHeight));
}
