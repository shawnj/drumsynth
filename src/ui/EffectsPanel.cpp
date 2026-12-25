#include "EffectsPanel.h"

namespace
{
const juce::Colour reverbColour { 0xff7ad67a };
const juce::Colour delayColour { 0xffc58cff };

const char* const knobNames[] { "Size", "Tone", "Level", "Feedback", "Tone", "Level" };

juce::String percent (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }
} // namespace

EffectsPanel::EffectsPanel()
{
    const drumsynth::SendFxSettings defaults;
    const float defaultValues[] { defaults.reverbSize, defaults.reverbTone, defaults.reverbLevel,
                                  defaults.delayFeedback, defaults.delayTone, defaults.delayLevel };
    const char* const tooltips[] {
        "Reverb size: how long the reverb rings (for Gated, how long the gate stays open)",
        "Reverb tone: dark to bright",
        "Reverb level: how loud the reverb returns",
        "Delay feedback: how many echoes",
        "Delay tone: each echo gets darker the lower this is",
        "Delay level: how loud the echoes return"
    };

    for (int i = 0; i < numKnobs; ++i)
    {
        auto& knob = knobs[(size_t) i];
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setColour (juce::Slider::rotarySliderFillColourId, i < delayFeedback ? reverbColour : delayColour);
        knob.setLookAndFeel (&knobLook);
        knob.setRange (0.0, i == delayFeedback ? (double) drumsynth::kMaxDelayFeedback : 1.0, 0.01);
        knob.textFromValueFunction = [] (double v) { return percent (v); };
        knob.setDoubleClickReturnValue (true, defaultValues[i]);
        knob.setValue (defaultValues[i], juce::dontSendNotification);
        knob.setTooltip (juce::String (tooltips[i]) + " (double-click for " + percent (defaultValues[i]) + ")");
        knob.onValueChange = [this] { changed(); updateKnobCaptions(); };
        knob.onDragEnd = [this] { updateKnobCaptions(); };
        knob.addMouseListener (this, false);
        addAndMakeVisible (knob);
    }

    for (int i = 0; i < drumsynth::kNumReverbTypes; ++i)
        reverbTypeBox.addItem (drumsynth::reverbTypeSpec ((drumsynth::ReverbType) i).name, i + 1);
    reverbTypeBox.setSelectedId (1 + (int) defaults.reverbType, juce::dontSendNotification);
    reverbTypeBox.onChange = [this] { changed(); updateTypeTooltip(); };
    addAndMakeVisible (reverbTypeBox);
    updateTypeTooltip();

    for (int i = 0; i < drumsynth::kNumDelaySyncs; ++i)
        delayTimeBox.addItem (drumsynth::delaySyncSpec ((drumsynth::DelaySync) i).name, i + 1);
    delayTimeBox.setSelectedId (1 + (int) defaults.delayTime, juce::dontSendNotification);
    delayTimeBox.setTooltip ("Delay time, as a note length: it follows the tempo");
    delayTimeBox.onChange = [this] { changed(); };
    addAndMakeVisible (delayTimeBox);

    auto styleCaption = [this] (juce::Label& label)
    {
        label.setFont (juce::FontOptions (10.0f));
        label.setJustificationType (juce::Justification::centred);
        label.setBorderSize ({});
        label.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
        label.setInterceptsMouseClicks (false, false);
        label.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (label);
    };

    for (auto& label : captions)
        styleCaption (label);
    styleCaption (delayTimeCaption);
    styleCaption (reverbTypeCaption);

    for (auto [title, colour] : { std::pair { &reverbTitle, reverbColour }, std::pair { &delayTitle, delayColour } })
    {
        title->setFont (juce::FontOptions (13.0f, juce::Font::bold));
        title->setJustificationType (juce::Justification::centredLeft);
        title->setColour (juce::Label::textColourId, colour);
        addAndMakeVisible (*title);
    }
    reverbTitle.setTooltip ("Shared reverb: turn up a track's Reverb send to use it");
    delayTitle.setTooltip ("Shared delay: turn up a track's Delay send to use it");

    updateKnobCaptions();
    shown = getSettings();
}

drumsynth::SendFxSettings EffectsPanel::getSettings() const
{
    drumsynth::SendFxSettings s;
    s.reverbType = drumsynth::toReverbType (reverbTypeBox.getSelectedId() - 1);
    s.reverbSize = (float) knobs[reverbSize].getValue();
    s.reverbTone = (float) knobs[reverbTone].getValue();
    s.reverbLevel = (float) knobs[reverbLevel].getValue();
    s.delayTime = drumsynth::toDelaySync (delayTimeBox.getSelectedId() - 1);
    s.delayFeedback = (float) knobs[delayFeedback].getValue();
    s.delayTone = (float) knobs[delayTone].getValue();
    s.delayLevel = (float) knobs[delayLevel].getValue();
    return s;
}

void EffectsPanel::setSettings (const drumsynth::SendFxSettings& settings)
{
    auto show = [this] (int index, float value)
    {
        if (auto& knob = knobs[(size_t) index]; ! knob.isMouseButtonDown())
            knob.setValue (value, juce::dontSendNotification);
    };

    const auto s = drumsynth::clampSendFx (settings);
    reverbTypeBox.setSelectedId (1 + (int) s.reverbType, juce::dontSendNotification);
    updateTypeTooltip();
    show (reverbSize, s.reverbSize);
    show (reverbTone, s.reverbTone);
    show (reverbLevel, s.reverbLevel);
    delayTimeBox.setSelectedId (1 + (int) s.delayTime, juce::dontSendNotification);
    show (delayFeedback, s.delayFeedback);
    show (delayTone, s.delayTone);
    show (delayLevel, s.delayLevel);
    updateKnobCaptions();
    shown = getSettings();
}

void EffectsPanel::updateTypeTooltip()
{
    const auto& spec = drumsynth::reverbTypeSpec (drumsynth::toReverbType (reverbTypeBox.getSelectedId() - 1));
    reverbTypeBox.setTooltip (juce::String ("Reverb type. ") + spec.name + ": " + spec.tooltip);
}

void EffectsPanel::changed()
{
    const auto before = std::exchange (shown, getSettings());
    if (onChange)
        onChange (before, shown);
}

void EffectsPanel::updateKnobCaptions (const juce::Component* leaving)
{
    for (int i = 0; i < numKnobs; ++i)
    {
        auto& knob = knobs[(size_t) i];
        const bool showValue = knob.isMouseButtonDown() || (&knob != leaving && knob.isMouseOver());
        const auto text = showValue ? knob.getTextFromValue (knob.getValue()) : juce::String (knobNames[i]);
        if (captions[(size_t) i].getText() != text)
            captions[(size_t) i].setText (text, juce::dontSendNotification);
    }
}

void EffectsPanel::mouseEnter (const juce::MouseEvent&) { updateKnobCaptions(); }
void EffectsPanel::mouseExit (const juce::MouseEvent& e) { updateKnobCaptions (e.eventComponent); }
void EffectsPanel::mouseUp (const juce::MouseEvent&) { updateKnobCaptions(); }

void EffectsPanel::paint (juce::Graphics& g)
{
    g.setColour (findColour (juce::ResizableWindow::backgroundColourId).brighter (0.06f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
}

void EffectsPanel::resized()
{
    auto area = getLocalBounds().reduced (8, 4);

    auto knobColumn = [&area, this] (int index)
    {
        auto column = area.removeFromLeft (56);
        captions[(size_t) index].setBounds (column.removeFromBottom (11));
        knobs[(size_t) index].setBounds (column.withSizeKeepingCentre (40, column.getHeight()));
    };

    reverbTitle.setBounds (area.removeFromLeft (64));
    {
        auto column = area.removeFromLeft (100);
        reverbTypeCaption.setBounds (column.removeFromBottom (11));
        reverbTypeBox.setBounds (column.withSizeKeepingCentre (92, 24));
    }
    area.removeFromLeft (8);
    for (int i : { reverbSize, reverbTone, reverbLevel })
        knobColumn (i);

    area.removeFromLeft (40);
    delayTitle.setBounds (area.removeFromLeft (56));
    {
        auto column = area.removeFromLeft (120);
        delayTimeCaption.setBounds (column.removeFromBottom (11));
        delayTimeBox.setBounds (column.withSizeKeepingCentre (112, 24));
    }
    area.removeFromLeft (8);
    for (int i : { delayFeedback, delayTone, delayLevel })
        knobColumn (i);
}
