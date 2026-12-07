#include "SettingsComponent.h"

namespace
{
// MIDI note number to a name such as "C1 (36)". Uses the convention where
// middle C (60) is C3, which matches most drum machines and DAWs on macOS.
juce::String noteName (int note)
{
    return juce::MidiMessage::getMidiNoteName (note, true, true, 3) + " (" + juce::String (note) + ")";
}

void styleHeader (juce::Label& label)
{
    label.setFont (juce::FontOptions (16.0f, juce::Font::bold));
}
} // namespace

SettingsComponent::SettingsComponent (juce::AudioDeviceManager& dm, AppSettings& s)
    : settings (s),
      deviceSelector (dm,
                      0, 0,  // no audio input
                      2, 2,  // output channels: stereo
                      true,  // show MIDI inputs
                      false, // no MIDI output
                      true,  // show channels as stereo pairs
                      false) // always show sample rate and buffer size
{
    addAndMakeVisible (deviceSelector);

    styleHeader (midiHeader);
    addAndMakeVisible (midiHeader);
    addAndMakeVisible (channelLabel);

    const auto map = settings.getMidiMap();

    channelBox.addItem ("Any", 1);
    for (int ch = 1; ch <= 16; ++ch)
        channelBox.addItem (juce::String (ch), ch + 1);
    channelBox.setSelectedId (map.channel + 1, juce::dontSendNotification);
    channelBox.onChange = [this] { midiMapEdited(); };
    addAndMakeVisible (channelBox);

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        noteLabels[(size_t) i].setText ("Track " + juce::String (i + 1), juce::dontSendNotification);
        addAndMakeVisible (noteLabels[(size_t) i]);

        auto& box = noteBoxes[(size_t) i];
        for (int note = 0; note < 128; ++note)
            box.addItem (noteName (note), note + 1);
        box.setSelectedId (map.notes[(size_t) i] + 1, juce::dontSendNotification);
        box.onChange = [this] { midiMapEdited(); };
        addAndMakeVisible (box);
    }
}

void SettingsComponent::midiMapEdited()
{
    drumsynth::MidiMap map;
    map.channel = juce::jmax (0, channelBox.getSelectedId() - 1);

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        map.notes[(size_t) i] = juce::jmax (0, noteBoxes[(size_t) i].getSelectedId() - 1);

    settings.setMidiMap (map);

    if (onMidiMapChanged)
        onMidiMapChanged (map);
}

void SettingsComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void SettingsComponent::resized()
{
    auto area = getLocalBounds().reduced (12);

    // The device selector sizes itself to its content; give it what remains
    // after the fixed sections below.
    constexpr int rowH = 26, gap = 6;
    const int fixedHeight = (rowH + gap) * (2 + drumsynth::kNumTracks) + 12;
    deviceSelector.setBounds (area.removeFromTop (juce::jmax (260, area.getHeight() - fixedHeight)));

    area.removeFromTop (12);

    auto row = [&] { auto r = area.removeFromTop (rowH); area.removeFromTop (gap); return r; };
    auto labelled = [&] (juce::Label& label, juce::Component& control)
    {
        auto r = row();
        label.setBounds (r.removeFromLeft (140));
        control.setBounds (r.removeFromLeft (220));
    };

    midiHeader.setBounds (row());
    labelled (channelLabel, channelBox);
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        labelled (noteLabels[(size_t) i], noteBoxes[(size_t) i]);
}
