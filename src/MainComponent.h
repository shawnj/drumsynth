#pragma once

#include "AppSettings.h"
#include "session/SynthSession.h"
#include "ui/SynthView.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>

// The app's window content: the drum synth view, plus what only the app has. It
// owns the audio device and MIDI input, and opens Settings.
//
// The audio callback advances the step sequencer, renders the synth engine
// with the steps at exact frames, and meters the output.
class MainComponent final : public juce::Component,
                            private juce::AudioIODeviceCallback,
                            private juce::MidiInputCallback,
                            private juce::ChangeListener
{
public:
    MainComponent();
    ~MainComponent() override;

    // Opens the first .drumsynth project among files (command line / Finder "Open With").
    void openFiles (const juce::StringArray& files) { view.openFiles (files); }

    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    // Audio thread
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    // MIDI thread
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;

    // Message thread
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    void openSettings();

    AppSettings settings;
    juce::AudioDeviceManager deviceManager;
    SynthSession session;
    SynthView view { session, settings, SynthView::Mode::app };
    juce::Component::SafePointer<juce::DialogWindow> settingsWindow;

    std::atomic<double> sampleRate { 44100.0 }; // shared between threads

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
