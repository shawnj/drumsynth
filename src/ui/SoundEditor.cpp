#include "SoundEditor.h"

namespace
{
const juce::Colour waveColour { 0xff5ac8fa };
const juce::Colour engineColour { 0xffffa64d };
const juce::Colour crushColour { 0xffff6b81 };
const juce::Colour reverbColour { 0xff7ad67a }; // as in EffectsPanel
const juce::Colour delayColour { 0xffc58cff };

juce::String formatHz (double hz)
{
    return hz >= 1000.0 ? juce::String (hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz"
                        : juce::String (juce::roundToInt (hz)) + " Hz";
}

juce::String formatValue (const drumsynth::ParamSpec& spec, double value)
{
    using U = drumsynth::ParamUnit;
    switch (spec.unit)
    {
        case U::hz: return formatHz (value);
        case U::seconds:
            return value < 1.0 ? juce::String (juce::roundToInt (value * 1000.0)) + " ms"
                               : juce::String (value, 2) + " s";
        case U::milliseconds: return juce::String (value, value < 10.0 ? 1 : 0) + " ms";
        case U::semitones:
        {
            const auto rounded = std::round (value * 10.0) / 10.0;
            return (rounded > 0.0 ? "+" : "") + juce::String (rounded, std::abs (rounded - std::round (rounded)) < 0.05 ? 0 : 1) + " st";
        }
        case U::percent: return juce::String (juce::roundToInt (value * 100.0)) + "%";
        case U::count: return juce::String (juce::roundToInt (value));
        case U::ratio: return "x" + juce::String (value, 2);
    }
    return juce::String (value, 2);
}

// Knob range for a parameter: even travel per octave for log parameters.
juce::NormalisableRange<double> rangeFor (const drumsynth::ParamSpec& spec)
{
    const auto lo = (double) spec.min, hi = (double) spec.max;

    if (spec.unit == drumsynth::ParamUnit::count)
        return { lo, hi, 1.0 };

    if (spec.logScale)
        return { lo, hi,
                 [] (double from, double to, double p) { return from * std::pow (to / from, p); },
                 [] (double from, double to, double v) { return std::log (v / from) / std::log (to / from); },
                 [] (double from, double to, double v) { return juce::jlimit (from, to, v); } };

    return { lo, hi };
}
} // namespace

SoundEditor::SoundEditor (SynthEngine& e) : engine (e)
{
    for (int i = 0; i < drumsynth::kNumEngines; ++i)
        engineBox.addItem (drumsynth::engineSpec ((drumsynth::EngineType) i).name, i + 1);
    engineBox.setTooltip ("The synth engine this track plays. Changing it starts from that engine's default sound.");
    engineBox.onChange = [this] { engineChosen(); };
    addAndMakeVisible (engineBox);

    resetButton.setTooltip ("Set every knob of this engine back to its default");
    resetButton.onClick = [this] { resetSound(); };
    addAndMakeVisible (resetButton);

    previewButton.setTooltip ("Play this track");
    previewButton.onClick = [this] { if (onPreview) onPreview(); };
    addAndMakeVisible (previewButton);

    infoLabel.setJustificationType (juce::Justification::centredLeft);
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
    addAndMakeVisible (infoLabel);

    auto setUpKnob = [this] (Knob& knob, juce::Colour colour)
    {
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setColour (juce::Slider::rotarySliderFillColourId, colour);
        knob.setLookAndFeel (&knobLook);
        // The caption shows the value while the mouse is over the knob or dragging it.
        knob.onDragEnd = [this] { updateKnobCaptions(); };
        knob.addMouseListener (this, false);
        addAndMakeVisible (knob);
    };

    for (int i = 0; i < drumsynth::kMaxParams; ++i)
    {
        setUpKnob (paramKnobs[(size_t) i], engineColour);
        paramKnobs[(size_t) i].onValueChange = [this, i] { paramChanged (i); updateKnobCaptions(); };
    }

    // Cutoff on a log scale, so each octave gets the same knob travel.
    drumsynth::ParamSpec cutoffSpec;
    cutoffSpec.min = drumsynth::kMinCutoffHz;
    cutoffSpec.max = drumsynth::kMaxCutoffHz;
    cutoffSpec.logScale = true;
    cutoffKnob.setNormalisableRange (rangeFor (cutoffSpec));
    cutoffKnob.textFromValueFunction = [] (double hz) { return formatHz (hz); };
    cutoffKnob.setDoubleClickReturnValue (true, drumsynth::kDefaultCutoffHz);
    cutoffKnob.setTooltip ("Filter cutoff, 20 Hz to 20 kHz (double-click for 1 kHz)");
    setUpKnob (cutoffKnob, waveColour);
    cutoffKnob.onValueChange = [this] { filterChanged(); updateKnobCaptions(); };

    resonanceKnob.setRange (0.0, 1.0, 0.01);
    resonanceKnob.textFromValueFunction = [] (double r) { return juce::String (juce::roundToInt (r * 100.0)) + "%"; };
    resonanceKnob.setDoubleClickReturnValue (true, drumsynth::kDefaultResonance);
    resonanceKnob.setTooltip ("Filter resonance (double-click for none)");
    setUpKnob (resonanceKnob, waveColour);
    resonanceKnob.onValueChange = [this] { filterChanged(); updateKnobCaptions(); };

    crushBitsKnob.setRange (drumsynth::kMinCrushBits, drumsynth::kMaxCrushBits, 0.1);
    crushBitsKnob.textFromValueFunction = [] (double bits)
    {
        return bits >= drumsynth::kMaxCrushBits ? juce::String ("Off") : juce::String (bits, 1) + " bit";
    };
    crushBitsKnob.setDoubleClickReturnValue (true, drumsynth::kMaxCrushBits);
    crushBitsKnob.setTooltip ("Bitcrusher bit depth: lower is grittier (double-click for off)");
    setUpKnob (crushBitsKnob, crushColour);
    crushBitsKnob.onValueChange = [this] { crushChanged(); updateKnobCaptions(); };

    drumsynth::ParamSpec rateSpec;
    rateSpec.min = drumsynth::kMinCrushRateHz;
    rateSpec.max = drumsynth::kMaxCrushRateHz;
    rateSpec.logScale = true;
    crushRateKnob.setNormalisableRange (rangeFor (rateSpec));
    crushRateKnob.textFromValueFunction = [] (double hz)
    {
        return hz >= drumsynth::kMaxCrushRateHz * 0.999 ? juce::String ("Off") : formatHz (hz);
    };
    crushRateKnob.setDoubleClickReturnValue (true, drumsynth::kMaxCrushRateHz);
    crushRateKnob.setTooltip ("Bitcrusher sample rate: lower is more aliased and lo-fi (double-click for off)");
    setUpKnob (crushRateKnob, crushColour);
    crushRateKnob.onValueChange = [this] { crushChanged(); updateKnobCaptions(); };

    for (auto [knob, colour, tip] : { std::tuple { &reverbSendKnob, reverbColour, "How much of this track goes to the shared reverb" },
                                      std::tuple { &delaySendKnob, delayColour, "How much of this track goes to the shared delay" } })
    {
        knob->setRange (0.0, 1.0, 0.01);
        knob->textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
        knob->setDoubleClickReturnValue (true, 0.0);
        knob->setTooltip (juce::String (tip) + " (double-click for none)");
        setUpKnob (*knob, colour);
        knob->onValueChange = [this] { sendsChanged(); updateKnobCaptions(); };
    }

    filterTypeBox.addItem ("Off", 1 + (int) drumsynth::FilterType::off);
    filterTypeBox.addItem ("Low-pass", 1 + (int) drumsynth::FilterType::lowPass);
    filterTypeBox.addItem ("High-pass", 1 + (int) drumsynth::FilterType::highPass);
    filterTypeBox.addItem ("Band-pass", 1 + (int) drumsynth::FilterType::bandPass);
    filterTypeBox.setTooltip ("Filter type for this track");
    filterTypeBox.onChange = [this] { filterChanged(); };
    addAndMakeVisible (filterTypeBox);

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

    for (auto& label : paramLabels)
        styleCaption (label);
    for (auto* label : { &engineLabel, &filterLabel, &cutoffLabel, &resonanceLabel, &crushBitsLabel, &crushRateLabel,
                         &reverbSendLabel, &delaySendLabel })
        styleCaption (*label);

    soundChanged();
}

void SoundEditor::setTrackIndex (int index)
{
    trackIndex = index;
    soundChanged();
}

void SoundEditor::soundChanged()
{
    refreshControls();
    rebuildHit();
    repaint();
}

void SoundEditor::refreshControls()
{
    const auto sound = engine.getSound (trackIndex);
    const auto& spec = drumsynth::engineSpec (sound.engine);

    engineBox.setSelectedId (1 + (int) sound.engine, juce::dontSendNotification);

    for (int i = 0; i < drumsynth::kMaxParams; ++i)
    {
        auto& knob = paramKnobs[(size_t) i];
        const bool used = i < spec.numParams;
        knob.setVisible (used);
        paramLabels[(size_t) i].setVisible (used);
        if (! used)
            continue;

        const auto& p = spec.params[(size_t) i];
        knob.setNormalisableRange (rangeFor (p));
        knob.textFromValueFunction = [p] (double v) { return formatValue (p, v); };
        knob.setDoubleClickReturnValue (true, p.def);
        knob.setTooltip (juce::String (p.name) + ": " + p.tooltip + " (double-click for " + formatValue (p, p.def) + ")");
        knob.setValue (sound.params[(size_t) i], juce::dontSendNotification);
    }

    filterTypeBox.setSelectedId (1 + (int) engine.getFilterType (trackIndex), juce::dontSendNotification);
    cutoffKnob.setValue (engine.getFilterCutoff (trackIndex), juce::dontSendNotification);
    resonanceKnob.setValue (engine.getFilterResonance (trackIndex), juce::dontSendNotification);

    const bool filterOn = engine.getFilterType (trackIndex) != drumsynth::FilterType::off;
    cutoffKnob.setEnabled (filterOn);
    resonanceKnob.setEnabled (filterOn);
    cutoffKnob.setAlpha (filterOn ? 1.0f : 0.4f);
    resonanceKnob.setAlpha (filterOn ? 1.0f : 0.4f);

    crushBitsKnob.setValue (engine.getCrushBits (trackIndex), juce::dontSendNotification);
    crushRateKnob.setValue (engine.getCrushRate (trackIndex), juce::dontSendNotification);
    reverbSendKnob.setValue (engine.getReverbSend (trackIndex), juce::dontSendNotification);
    delaySendKnob.setValue (engine.getDelaySend (trackIndex), juce::dontSendNotification);

    updateKnobCaptions();
}

void SoundEditor::engineChosen()
{
    const auto type = drumsynth::toEngineType (engineBox.getSelectedId() - 1);
    if (type == engine.getEngine (trackIndex))
        return;

    engine.setEngine (trackIndex, type);
    soundChanged();
    if (onEngineChanged)
        onEngineChanged (trackIndex);
}

void SoundEditor::resetSound()
{
    engine.setEngine (trackIndex, engine.getEngine (trackIndex));
    soundChanged();
}

void SoundEditor::paramChanged (int index)
{
    engine.setParam (trackIndex, index, (float) paramKnobs[(size_t) index].getValue());
    rebuildHit();
    repaint (waveformArea);
}

void SoundEditor::filterChanged()
{
    const auto type = drumsynth::toFilterType (filterTypeBox.getSelectedId() - 1);
    engine.setFilter (trackIndex, type, (float) cutoffKnob.getValue(), (float) resonanceKnob.getValue());
    refreshControls();
}

void SoundEditor::crushChanged()
{
    engine.setCrush (trackIndex, (float) crushBitsKnob.getValue(), (float) crushRateKnob.getValue());
}

void SoundEditor::sendsChanged()
{
    engine.setSends (trackIndex, (float) reverbSendKnob.getValue(), (float) delaySendKnob.getValue());
}

void SoundEditor::updateKnobCaptions (const juce::Component* leaving)
{
    auto caption = [leaving] (juce::Slider& knob, juce::Label& label, const juce::String& name)
    {
        const bool showValue = knob.isMouseButtonDown() || (&knob != leaving && knob.isMouseOver());
        const auto text = showValue ? knob.getTextFromValue (knob.getValue()) : name;
        if (label.getText() != text)
            label.setText (text, juce::dontSendNotification);
    };

    const auto& spec = drumsynth::engineSpec (engine.getEngine (trackIndex));
    for (int i = 0; i < spec.numParams; ++i)
        caption (paramKnobs[(size_t) i], paramLabels[(size_t) i], spec.params[(size_t) i].name);
    caption (cutoffKnob, cutoffLabel, "Cutoff");
    caption (resonanceKnob, resonanceLabel, "Res");
    caption (crushBitsKnob, crushBitsLabel, "Bits");
    caption (crushRateKnob, crushRateLabel, "Rate");
    caption (reverbSendKnob, reverbSendLabel, "Reverb");
    caption (delaySendKnob, delaySendLabel, "Delay");
}

void SoundEditor::mouseEnter (const juce::MouseEvent&) { updateKnobCaptions(); }
void SoundEditor::mouseExit (const juce::MouseEvent& e) { updateKnobCaptions (e.eventComponent); }
void SoundEditor::mouseUp (const juce::MouseEvent&) { updateKnobCaptions(); }

void SoundEditor::mouseDown (const juce::MouseEvent& e)
{
    // A click on the picture plays the sound, like Preview.
    if (e.eventComponent == this && waveformArea.contains (e.getPosition()) && onPreview)
        onPreview();
}

void SoundEditor::rebuildHit()
{
    const auto sound = engine.getSound (trackIndex);
    hit = drumsynth::renderHit (sound.engine, sound.params, previewRate, 4.0);

    const double seconds = (double) hit.size() / previewRate;
    // A little room after the hit, and never so short that a closed hat is a smear.
    shownSeconds = juce::jmax (0.1, seconds * 1.08);

    infoLabel.setText (juce::String (drumsynth::engineSpec (sound.engine).name) + "  ·  "
                           + (seconds < 1.0 ? juce::String (juce::roundToInt (seconds * 1000.0)) + " ms"
                                            : juce::String (seconds, 2) + " s"),
                       juce::dontSendNotification);
    rebuildPeaks();
}

void SoundEditor::rebuildPeaks()
{
    peaks.clear();
    const int width = waveformArea.getWidth();
    if (hit.empty() || width <= 0)
        return;

    peaks.resize ((size_t) width);
    const double framesPerPixel = shownSeconds * previewRate / (double) width;

    for (int x = 0; x < width; ++x)
    {
        const auto from = (size_t) (framesPerPixel * x);
        const auto to = juce::jmin (hit.size(), juce::jmax (from + 1, (size_t) (framesPerPixel * (x + 1))));
        float lo = 0.0f, hi = 0.0f;
        for (size_t i = from; i < to; ++i)
        {
            lo = juce::jmin (lo, hit[i]);
            hi = juce::jmax (hi, hit[i]);
        }
        peaks[(size_t) x] = { lo, hi };
    }
}

void SoundEditor::updatePlayPosition()
{
    const auto frames = engine.getFramesPlayed (trackIndex);
    const double seconds = frames >= 0 ? (double) frames / outputRate : -1.0;
    if (! juce::approximatelyEqual (seconds, playSeconds))
    {
        playSeconds = seconds;
        repaint (waveformArea);
    }
}

void SoundEditor::resized()
{
    auto area = getLocalBounds().reduced (8);

    auto top = area.removeFromTop (22);
    previewButton.setBounds (top.removeFromRight (80));
    top.removeFromRight (8);
    resetButton.setBounds (top.removeFromRight (70));
    top.removeFromRight (8);
    infoLabel.setBounds (top);
    area.removeFromTop (4);

    // Engine, its knobs, then the filter: each control sits above its caption, like the lanes.
    auto controls = area.removeFromTop (52);
    {
        auto column = controls.removeFromLeft (120);
        engineLabel.setBounds (column.removeFromBottom (11));
        engineBox.setBounds (column.withSizeKeepingCentre (116, 24));
    }
    controls.removeFromLeft (14);

    for (int i = 0; i < drumsynth::kMaxParams; ++i)
    {
        auto column = controls.removeFromLeft (62);
        paramLabels[(size_t) i].setBounds (column.removeFromBottom (11));
        paramKnobs[(size_t) i].setBounds (column.withSizeKeepingCentre (44, column.getHeight()));
    }

    controls.removeFromLeft (20);
    {
        auto column = controls.removeFromLeft (110);
        filterLabel.setBounds (column.removeFromBottom (11));
        filterTypeBox.setBounds (column.withSizeKeepingCentre (106, 24));
    }
    controls.removeFromLeft (6);
    auto smallKnob = [&controls] (Knob& knob, juce::Label& label)
    {
        auto column = controls.removeFromLeft (50);
        label.setBounds (column.removeFromBottom (11));
        knob.setBounds (column.withSizeKeepingCentre (44, column.getHeight()));
    };
    smallKnob (cutoffKnob, cutoffLabel);
    smallKnob (resonanceKnob, resonanceLabel);

    // Bitcrusher, then the sends to the shared reverb and delay.
    controls.removeFromLeft (16);
    smallKnob (crushBitsKnob, crushBitsLabel);
    smallKnob (crushRateKnob, crushRateLabel);
    controls.removeFromLeft (16);
    smallKnob (reverbSendKnob, reverbSendLabel);
    smallKnob (delaySendKnob, delaySendLabel);
    area.removeFromTop (8);

    waveformArea = area;
    rebuildPeaks();
}

void SoundEditor::paint (juce::Graphics& g)
{
    const auto bg = findColour (juce::ResizableWindow::backgroundColourId);
    g.setColour (bg.brighter (0.06f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    const auto wave = waveformArea.toFloat();
    g.setColour (bg.darker (0.35f));
    g.fillRect (wave);

    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawHorizontalLine ((int) wave.getCentreY(), wave.getX(), wave.getRight());

    // Time grid: a faint line every 100 ms (every second past 2 s).
    const double step = shownSeconds > 2.0 ? 1.0 : (shownSeconds > 0.6 ? 0.1 : 0.05);
    g.setFont (juce::FontOptions (10.0f));
    for (double t = step; t < shownSeconds; t += step)
    {
        const float x = wave.getX() + (float) (t / shownSeconds) * wave.getWidth();
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawVerticalLine ((int) x, wave.getY(), wave.getBottom());
        g.setColour (juce::Colours::white.withAlpha (0.3f));
        const auto text = t < 1.0 ? juce::String (juce::roundToInt (t * 1000.0)) + " ms" : juce::String (t, 1) + " s";
        g.drawText (text, juce::Rectangle<float> (x + 3.0f, wave.getBottom() - 14.0f, 60.0f, 12.0f),
                    juce::Justification::centredLeft);
    }

    const float mid = wave.getCentreY(), halfHeight = wave.getHeight() * 0.48f;
    g.setColour (waveColour.withAlpha (0.9f));
    for (size_t i = 0; i < peaks.size(); ++i)
    {
        const float x = wave.getX() + (float) i;
        g.drawVerticalLine ((int) x, mid - juce::jmin (1.0f, peaks[i].second) * halfHeight,
                            mid - juce::jmax (-1.0f, peaks[i].first) * halfHeight + 1.0f);
    }

    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (trackName, waveformArea.reduced (8, 6), juce::Justification::topLeft);

    if (playSeconds >= 0.0 && playSeconds <= shownSeconds)
    {
        g.setColour (juce::Colours::white);
        g.fillRect (wave.getX() + (float) (playSeconds / shownSeconds) * wave.getWidth() - 0.5f, wave.getY(), 1.5f,
                    wave.getHeight());
    }
}
