#pragma once

#include "engine/SynthEngine.h"
#include "ui/KnobLook.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <vector>

// The selected track's synth: which engine it uses, that engine's knobs, the
// track filter, bitcrusher and reverb/delay sends, and a picture of one hit with a cursor that follows playback.
// It takes the place the sampler's waveform and loop editor had.
class SoundEditor final : public juce::Component
{
public:
    explicit SoundEditor (SynthEngine& engine);

    void setTrackIndex (int index);
    int getTrackIndex() const { return trackIndex; }
    void setTrackName (const juce::String& name) { trackName = name; repaint(); }

    // Re-read the track's sound from the engine (after a project loads).
    void soundChanged();

    // Shows what a plugin's host automated since the last call (from a timer).
    void showHostChanges();

    // The device's sample rate, to place the play cursor.
    void setOutputSampleRate (double rate) { outputRate = rate > 0.0 ? rate : 44100.0; }

    // Called by the UI timer to move the play cursor.
    void updatePlayPosition();

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;

    std::function<void()> onPreview;
    // The track's engine changed (the lane shows the engine's name).
    std::function<void (int track)> onEngineChanged;

private:
    using Knob = juce::Slider;

    void engineChosen();
    void resetSound();
    void paramChanged (int index);
    void filterTypeChosen();
    void refreshControls();
    void refreshValues();
    void rebuildHit();
    void rebuildPeaks();
    void updateKnobCaptions (const juce::Component* leaving = nullptr);

    SynthEngine& engine;
    int trackIndex = 0;
    juce::String trackName { "Track 1" };
    double outputRate = 44100.0;

    // One hit at a fixed preview rate, and its min/max per pixel column.
    static constexpr double previewRate = 48000.0;
    std::vector<float> hit;
    drumsynth::ParamValues hitParams {};
    drumsynth::EngineType shownEngine = drumsynth::EngineType::kick;
    std::vector<std::pair<float, float>> peaks;
    double shownSeconds = 0.5; // time across the picture
    double playSeconds = -1.0;

    juce::ComboBox engineBox;
    juce::TextButton resetButton { "Reset" };
    juce::TextButton previewButton { "Preview" };
    juce::Label infoLabel;

    KnobLook knobLook; // declared before the knobs so it outlives them
    std::array<Knob, drumsynth::kMaxParams> paramKnobs;
    std::array<juce::Label, drumsynth::kMaxParams> paramLabels;
    Knob cutoffKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    Knob resonanceKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    Knob crushBitsKnob, crushRateKnob, reverbSendKnob, delaySendKnob;
    juce::ComboBox filterTypeBox;
    juce::Label engineLabel { {}, "Engine" }, filterLabel { {}, "Filter" }, cutoffLabel { {}, "Cutoff" },
        resonanceLabel { {}, "Res" }, crushBitsLabel { {}, "Bits" }, crushRateLabel { {}, "Rate" },
        reverbSendLabel { {}, "Reverb" }, delaySendLabel { {}, "Delay" };

    juce::Rectangle<int> waveformArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundEditor)
};
