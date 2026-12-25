#pragma once

#include "PluginProcessor.h"
#include "ui/SynthView.h"

// The plugin's window: the drum synth view, scaled to whatever size the host or
// the user gives it.
class DrumSynthEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit DrumSynthEditor (DrumSynthProcessor& processor);
    ~DrumSynthEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override { synth.tellHostAboutEdits(); }
    void openSettings();

    DrumSynthProcessor& synth;
    SynthView view;
    juce::TooltipWindow tooltips { this };
    juce::Component::SafePointer<juce::DialogWindow> settingsWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumSynthEditor)
};
