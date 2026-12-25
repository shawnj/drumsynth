#pragma once

#include "SendFx.h"
#include "ui/KnobLook.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// The shared reverb and delay that every track can send to (each track's
// send knobs are in the sound editor). One strip under the sound editor.
class EffectsPanel final : public juce::Component
{
public:
    EffectsPanel();

    drumsynth::SendFxSettings getSettings() const;
    void setSettings (const drumsynth::SendFxSettings& settings); // does not notify; a knob being dragged stays with the mouse

    // The settings shown before and after an edit. Only what differs was edited:
    // a host may be automating the others.
    std::function<void (const drumsynth::SendFxSettings& before, const drumsynth::SendFxSettings& after)> onChange;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    static constexpr int preferredHeight = 60;

private:
    enum KnobId { reverbSize, reverbTone, reverbLevel, delayFeedback, delayTone, delayLevel, numKnobs };

    void changed();
    void updateTypeTooltip();
    void updateKnobCaptions (const juce::Component* leaving = nullptr);

    drumsynth::SendFxSettings shown;

    KnobLook knobLook; // declared before the knobs so it outlives them
    std::array<juce::Slider, numKnobs> knobs;
    std::array<juce::Label, numKnobs> captions;
    juce::ComboBox reverbTypeBox, delayTimeBox;
    juce::Label reverbTypeCaption { {}, "Type" };
    juce::Label delayTimeCaption { {}, "Time" };
    juce::Label reverbTitle { {}, "Reverb" }, delayTitle { {}, "Delay" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectsPanel)
};
