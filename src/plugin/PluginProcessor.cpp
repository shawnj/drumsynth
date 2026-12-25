#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "ui/ParamFormat.h"

namespace
{
constexpr int stateMagic = 0x4452554d; // "DRUM"
constexpr int stateVersion = 1;

using Range = juce::NormalisableRange<float>;
using Kind = SynthParameter::Kind;

// --- Parameter values from text (paramformat has the other direction) ---

float plainNumber (const juce::String& text) { return text.trim().getFloatValue(); }
float percentValue (const juce::String& text) { return plainNumber (text) / 100.0f; }
float frequencyValue (const juce::String& text) { return plainNumber (text) * (text.containsIgnoreCase ("k") ? 1000.0f : 1.0f); }
float volumeValue (const juce::String& text) { return text.containsIgnoreCase ("inf") ? drumsynth::kMinVolumeDb : plainNumber (text); }

float panValue (const juce::String& text)
{
    const auto t = text.trim().toUpperCase();
    const float amount = t.retainCharacters ("0123456789.").getFloatValue() / 100.0f;
    return t.startsWith ("L") || t.startsWith ("-") ? -amount : amount;
}

float crushBitsValue (const juce::String& text) { return text.containsIgnoreCase ("off") ? drumsynth::kMaxCrushBits : plainNumber (text); }
float crushRateValue (const juce::String& text) { return text.containsIgnoreCase ("off") ? drumsynth::kMaxCrushRateHz : frequencyValue (text); }
float swingValue (const juce::String& text) { return text.containsIgnoreCase ("straight") ? (float) drumsynth::kStraightSwing : plainNumber (text); }

juce::String switchText (float v) { return v >= 0.5f ? "On" : "Off"; }
float switchValue (const juce::String& text) { return text.trim().equalsIgnoreCase ("on") || plainNumber (text) >= 0.5f ? 1.0f : 0.0f; }

Range skewed (float low, float high, float step, float centre)
{
    Range range (low, high, step);
    range.setSkewForCentre (centre);
    return range;
}
} // namespace

DrumSynthProcessor::BusesProperties DrumSynthProcessor::makeBuses()
{
    auto buses = BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true);
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        buses = buses.withOutput ("Track " + juce::String (i + 1), juce::AudioChannelSet::stereo(), false);
    return buses;
}

DrumSynthProcessor::DrumSynthProcessor() : AudioProcessor (makeBuses())
{
    addParameters();
    knownState = describeUnautomatedState();
    knownEngines = getEngines();
}

DrumSynthProcessor::~DrumSynthProcessor()
{
    cancelPendingUpdate();
}

// The ranges and steps match the controls in the window. A parameter's id is
// stored in the host's projects, so ids must never change, and neither may the
// order of the choices. New parameters go at the end.
void DrumSynthProcessor::addParameters()
{
    auto& engine = session.engine;
    auto& sequencer = session.sequencer;

    auto make = [this] (const juce::String& id, const juce::String& name, Range range, float initial, Kind kind,
                        SynthParameter::Access access)
    {
        auto parameter = std::make_unique<SynthParameter> (juce::ParameterID { id, 1 }, name, std::move (range), initial,
                                                           kind, std::move (access));
        parameters.push_back (parameter.get());
        return parameter;
    };

    // One of names, by its place in the list.
    auto makeChoice = [&make] (const juce::String& id, const juce::String& name, const juce::StringArray& names, int initial,
                               std::function<int()> get, std::function<void (int)> set)
    {
        return make (id, name, Range (0.0f, (float) (names.size() - 1), 1.0f), (float) initial, Kind::choice,
                     { [get] { return (float) get(); }, [set] (float v) { set (juce::roundToInt (v)); },
                       [names] (float v) { return names[juce::roundToInt (v)]; },
                       [names] (const juce::String& text) { return (float) juce::jmax (0, names.indexOf (text.trim(), true)); } });
    };

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto number = juce::String (i + 1);
        const auto idStart = "t" + number + "_", nameStart = "T" + number + " ";
        auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("track" + number, "Track " + number, "|");

        auto add = [&] (const char* id, const char* name, Range range, float initial, SynthParameter::Access access, Kind kind = Kind::continuous)
        {
            group->addChild (make (idStart + id, nameStart + name, std::move (range), initial, kind, std::move (access)));
        };

        add ("volume", "Volume", skewed (drumsynth::kMinVolumeDb, drumsynth::kMaxVolumeDb, 0.1f, -12.0f), drumsynth::kDefaultVolumeDb,
             { [&engine, i] { return engine.getVolumeDb (i); }, [&engine, i] (float v) { engine.setVolumeDb (i, v); },
               paramformat::formatVolume, volumeValue });
        add ("pan", "Pan", Range (-1.0f, 1.0f, 0.01f), 0.0f,
             { [&engine, i] { return engine.getPan (i); }, [&engine, i] (float v) { engine.setPan (i, v); },
               paramformat::formatPan, panValue });
        add ("mute", "Mute", Range (0.0f, 1.0f, 1.0f), 0.0f,
             { [this, i] { return session.isMuted (i) ? 1.0f : 0.0f; }, [this, i] (float v) { session.setMuted (i, v >= 0.5f); },
               switchText, switchValue }, Kind::onOff);
        add ("solo", "Solo", Range (0.0f, 1.0f, 1.0f), 0.0f,
             { [this, i] { return session.isSoloed (i) ? 1.0f : 0.0f; }, [this, i] (float v) { session.setSoloed (i, v >= 0.5f); },
               switchText, switchValue }, Kind::onOff);
        add ("swing", "Swing", Range ((float) drumsynth::kStraightSwing, (float) drumsynth::kMaxSwing, 1.0f), (float) drumsynth::kStraightSwing,
             { [&sequencer, i] { return (float) sequencer.getSwing (i); }, [&sequencer, i] (float v) { sequencer.setSwing (i, v); },
               paramformat::formatSwing, swingValue });

        // The engine's own knobs, by position. What they are called and do
        // depends on the engine the track uses, so the value here is how far
        // the knob is turned, 0..1.
        for (int k = 0; k < drumsynth::kMaxParams; ++k)
        {
            auto spec = [&engine, i, k]() -> const drumsynth::ParamSpec*
            {
                const auto& e = drumsynth::engineSpec (engine.getEngine (i));
                return k < e.numParams ? &e.params[(size_t) k] : nullptr;
            };
            auto turned = [] (const drumsynth::ParamSpec& s, float v)
            {
                return paramformat::rangeFor<float> (s).convertTo0to1 (juce::jlimit (s.min, s.max, v));
            };

            const auto knob = juce::String (k + 1);
            SynthParameter::Access access;
            access.get = [&engine, i, k, spec, turned] { const auto* s = spec(); return s != nullptr ? turned (*s, engine.getParam (i, k)) : 0.0f; };
            access.set = [&engine, i, k, spec] (float v)
            {
                if (const auto* s = spec())
                    engine.setParam (i, k, paramformat::rangeFor<float> (*s).convertFrom0to1 (v));
            };
            access.toText = [spec] (float v)
            {
                const auto* s = spec();
                return s != nullptr ? paramformat::formatValue (*s, paramformat::rangeFor<float> (*s).convertFrom0to1 (v)) : juce::String ("-");
            };
            access.fromText = [spec, turned] (const juce::String& text)
            {
                const auto* s = spec();
                return s != nullptr ? turned (*s, paramformat::parseValue (*s, text)) : 0.0f;
            };
            access.name = [spec, nameStart, knob]
            {
                const auto* s = spec();
                return nameStart + (s != nullptr ? juce::String (s->name) : "Knob " + knob + " (unused)");
            };
            access.initial = [spec, turned] { const auto* s = spec(); return s != nullptr ? turned (*s, s->def) : 0.0f; };
            group->addChild (make (idStart + "knob" + knob, nameStart + "Knob " + knob, Range (0.0f, 1.0f), 0.0f, Kind::continuous, std::move (access)));
        }

        group->addChild (makeChoice (idStart + "filterType", nameStart + "Filter Type", paramformat::filterTypeNames(), (int) drumsynth::FilterType::off,
                                     [&engine, i] { return (int) engine.getFilterType (i); },
                                     [&engine, i] (int v) { engine.setFilterType (i, drumsynth::toFilterType (v)); }));
        add ("cutoff", "Cutoff", paramformat::rangeFor<float> (paramformat::cutoffSpec()), drumsynth::kDefaultCutoffHz,
             { [&engine, i] { return engine.getFilterCutoff (i); }, [&engine, i] (float v) { engine.setFilterCutoff (i, v); },
               paramformat::formatHz, frequencyValue });
        add ("resonance", "Resonance", Range (0.0f, 1.0f, 0.01f), drumsynth::kDefaultResonance,
             { [&engine, i] { return engine.getFilterResonance (i); }, [&engine, i] (float v) { engine.setFilterResonance (i, v); },
               paramformat::formatPercent, percentValue });
        add ("crushBits", "Crush Bits", Range (drumsynth::kMinCrushBits, drumsynth::kMaxCrushBits, 0.1f), drumsynth::kMaxCrushBits,
             { [&engine, i] { return engine.getCrushBits (i); }, [&engine, i] (float v) { engine.setCrushBits (i, v); },
               paramformat::formatCrushBits, crushBitsValue });
        add ("crushRate", "Crush Rate", paramformat::rangeFor<float> (paramformat::crushRateSpec()), drumsynth::kMaxCrushRateHz,
             { [&engine, i] { return engine.getCrushRate (i); }, [&engine, i] (float v) { engine.setCrushRate (i, v); },
               paramformat::formatCrushRate, crushRateValue });
        add ("reverbSend", "Reverb Send", Range (0.0f, 1.0f, 0.01f), 0.0f,
             { [&engine, i] { return engine.getReverbSend (i); }, [&engine, i] (float v) { engine.setReverbSend (i, v); },
               paramformat::formatPercent, percentValue });
        add ("delaySend", "Delay Send", Range (0.0f, 1.0f, 0.01f), 0.0f,
             { [&engine, i] { return engine.getDelaySend (i); }, [&engine, i] (float v) { engine.setDelaySend (i, v); },
               paramformat::formatPercent, percentValue });

        addParameterGroup (std::move (group));
    }

    // The shared reverb and delay. Each one changes only its own setting.
    const drumsynth::SendFxSettings defaults;
    auto edit = [&engine] (auto change)
    {
        const auto before = engine.getSendFx();
        auto after = before;
        change (after);
        engine.changeSendFx (before, after);
    };
    auto addAmount = [&] (const char* id, const char* name, float drumsynth::SendFxSettings::* field, float most)
    {
        addParameter (make (id, name, Range (0.0f, most, 0.01f), defaults.*field, Kind::continuous,
                            { [&engine, field] { return engine.getSendFx().*field; },
                              [edit, field] (float v) { edit ([field, v] (auto& fx) { fx.*field = v; }); },
                              paramformat::formatPercent, percentValue }).release());
    };

    juce::StringArray reverbTypes, delayTimes;
    for (int i = 0; i < drumsynth::kNumReverbTypes; ++i)
        reverbTypes.add (drumsynth::reverbTypeSpec ((drumsynth::ReverbType) i).name);
    for (int i = 0; i < drumsynth::kNumDelaySyncs; ++i)
        delayTimes.add (drumsynth::delaySyncSpec ((drumsynth::DelaySync) i).name);

    addParameter (makeChoice ("reverbType", "Reverb Type", reverbTypes, (int) defaults.reverbType,
                              [&engine] { return (int) engine.getSendFx().reverbType; },
                              [edit] (int v) { edit ([v] (auto& fx) { fx.reverbType = drumsynth::toReverbType (v); }); }).release());
    addAmount ("reverbSize", "Reverb Size", &drumsynth::SendFxSettings::reverbSize, 1.0f);
    addAmount ("reverbTone", "Reverb Tone", &drumsynth::SendFxSettings::reverbTone, 1.0f);
    addAmount ("reverbLevel", "Reverb Level", &drumsynth::SendFxSettings::reverbLevel, 1.0f);
    addParameter (makeChoice ("delayTime", "Delay Time", delayTimes, (int) defaults.delayTime,
                              [&engine] { return (int) engine.getSendFx().delayTime; },
                              [edit] (int v) { edit ([v] (auto& fx) { fx.delayTime = drumsynth::toDelaySync (v); }); }).release());
    addAmount ("delayFeedback", "Delay Feedback", &drumsynth::SendFxSettings::delayFeedback, drumsynth::kMaxDelayFeedback);
    addAmount ("delayTone", "Delay Tone", &drumsynth::SendFxSettings::delayTone, 1.0f);
    addAmount ("delayLevel", "Delay Level", &drumsynth::SendFxSettings::delayLevel, 1.0f);

    addParameter (make ("patternOn", "Pattern On", Range (0.0f, 1.0f, 1.0f), 1.0f, Kind::onOff,
                        { [&sequencer] { return sequencer.isPatternOn() ? 1.0f : 0.0f; },
                          [&sequencer] (float v) { sequencer.setPatternOn (v >= 0.5f); }, switchText, switchValue }).release());
}

// ---------------------------------------------------------------------------
// Audio thread

bool DrumSynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (! layouts.inputBuses.isEmpty() || layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    for (int bus = 1; bus < layouts.outputBuses.size(); ++bus)
        if (const auto& set = layouts.outputBuses.getReference (bus); ! set.isDisabled() && set != juce::AudioChannelSet::stereo())
            return false;
    return true;
}

void DrumSynthProcessor::prepareToPlay (double sampleRate, int)
{
    session.engine.prepare (sampleRate);
    wasPlaying = false;
}

drumsynth::HostPosition DrumSynthProcessor::readHostPosition()
{
    drumsynth::HostPosition host;
    host.bpm = session.getBpm();

    const auto* hostClock = getPlayHead();
    const auto position = hostClock != nullptr ? hostClock->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>();
    if (! position.hasValue())
        return host; // not playing

    host.playing = position->getIsPlaying();
    if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 0.0)
        host.bpm = *bpm;

    if (const auto beat = position->getPpqPosition(); beat.hasValue())
        host.beat = *beat;
    else if (const auto seconds = position->getTimeInSeconds(); seconds.hasValue())
        host.beat = *seconds * host.bpm / 60.0;
    else
        host.playing = false; // nowhere to play from

    if (const auto loop = position->getLoopPoints(); loop.hasValue() && position->getIsLooping())
    {
        host.looping = true;
        host.loopStart = loop->ppqStart;
        host.loopEnd = loop->ppqEnd;
    }
    return host;
}

int DrumSynthProcessor::addMidi (const juce::MidiBuffer& midi, Events& events, int count, int numFrames)
{
    const auto map = session.getMidiMap();

    for (const auto metadata : midi)
    {
        // Drum hits are one-shots, so note-offs (and All Notes Off) are ignored.
        const auto message = metadata.getMessage();
        if (message.isAllSoundOff())
        {
            session.engine.stopAll();
            continue;
        }

        if (! message.isNoteOn())
            continue;

        const int track = map.trackForNote (message.getNoteNumber(), message.getChannel());
        if (track < 0)
            continue;

        session.noteHit (track);
        const int offset = juce::jlimit (0, numFrames - 1, metadata.samplePosition);
        count = drumsynth::insertEvent (events.data(), count, (int) events.size(), { offset, track, -1, message.getFloatVelocity() });
    }
    return count;
}

void DrumSynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    const int numFrames = buffer.getNumSamples();
    buffer.clear();
    if (numFrames == 0)
        return;

    const auto host = readHostPosition();
    if (juce::approximatelyEqual (host.bpm, session.getBpm()) == false)
        session.setBpm (host.bpm);
    session.updateMuteSolo();

    if (wasPlaying && ! host.playing)
        session.engine.stopAll();
    wasPlaying = host.playing;

    Events events;
    int count = session.sequencer.advanceWithHost (host, getSampleRate(), numFrames, events.data(), (int) events.size());
    count = addMidi (midi, events, count, numFrames);

    SynthEngine::TrackOuts trackOuts;
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        if (hasOwnOutput (i) && i + 1 < getBusCount (false))
            if (auto own = getBusBuffer (buffer, false, i + 1); own.getNumChannels() == 2)
                trackOuts[(size_t) i] = { own.getWritePointer (0), own.getWritePointer (1) };

    auto main = getBusBuffer (buffer, false, 0);
    session.engine.render (main.getArrayOfWritePointers(), main.getNumChannels(), numFrames, events.data(), count, &trackOuts);
    session.meterOutput (main.getArrayOfReadPointers(), main.getNumChannels(), numFrames);
}

// ---------------------------------------------------------------------------
// Saving in the host's project
//
// Two ints (magic and version), then the settings as JSON.

juce::var DrumSynthProcessor::stateToVar (const ProjectState& state) const
{
    const auto map = session.getMidiMap();
    juce::Array<juce::var> notes, outputs;
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        notes.add (map.notes[(size_t) i]);
        outputs.add (hasOwnOutput (i));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("project", project::toVar (state));
    root->setProperty ("midiChannel", map.channel);
    root->setProperty ("midiNotes", notes);
    root->setProperty ("ownOutputs", outputs);
    return juce::var (root);
}

void DrumSynthProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto root = stateToVar (session.capture());
    root.getDynamicObject()->setProperty ("patternOn", session.sequencer.isPatternOn());
    root.getDynamicObject()->setProperty ("editorWidth", editorWidth.load());

    juce::MemoryOutputStream out (destination, false);
    out.writeInt (stateMagic);
    out.writeInt (stateVersion);
    out.writeString (juce::JSON::toString (root, true));
}

void DrumSynthProcessor::setStateInformation (const void* data, int size)
{
    juce::MemoryInputStream in (data, (size_t) juce::jmax (0, size), false);
    if (in.readInt() != stateMagic || in.readInt() > stateVersion)
        return; // not ours, or from a newer version

    juce::var root;
    ProjectState state;
    if (juce::JSON::parse (in.readString(), root).failed() || ! root["project"].isObject()
        || project::fromVar (root["project"], state).isNotEmpty())
        return;

    restoring = true;
    session.apply (state);
    session.sequencer.setPatternOn (root.getProperty ("patternOn", true));

    drumsynth::MidiMap map;
    map.channel = juce::jlimit (0, 16, (int) root.getProperty ("midiChannel", 0));
    const auto notes = root["midiNotes"], outputs = root["ownOutputs"];
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        if (i < notes.size())
            map.notes[(size_t) i] = juce::jlimit (0, 127, (int) notes[i]);
        setOwnOutput (i, i < outputs.size() && (bool) outputs[i]);
    }
    session.setMidiMap (map);
    editorWidth = (int) root.getProperty ("editorWidth", 0);

    // The host reads the restored values itself.
    for (auto* parameter : parameters)
        parameter->markAsKnown();
    restored = true;
    restoring = false;
    triggerAsyncUpdate(); // the tracks may use other engines now
}

// ---------------------------------------------------------------------------
// Message thread

DrumSynthProcessor::Engines DrumSynthProcessor::getEngines() const
{
    Engines engines {};
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        engines[(size_t) i] = session.engine.getEngine (i);
    return engines;
}

// The names of a track's knobs follow its engine.
void DrumSynthProcessor::tellHostAboutKnobNames()
{
    if (const auto engines = getEngines(); engines != knownEngines)
    {
        knownEngines = engines;
        updateHostDisplay (ChangeDetails().withParameterInfoChanged (true));
    }
}

// Everything the host cannot see as a parameter, to notice when it changes.
juce::String DrumSynthProcessor::describeUnautomatedState() const
{
    const auto now = session.capture();
    ProjectState state; // defaults for everything that is a parameter, and the host's tempo
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto& from = now.tracks[(size_t) i];
        auto& t = state.tracks[(size_t) i];
        t.sound = { from.sound.engine, drumsynth::defaultParams (from.sound.engine) };
        t.noteValue = from.noteValue;
        t.numSteps = from.numSteps;
        t.stepMask = from.stepMask;
        t.name = from.name;
    }
    return juce::JSON::toString (stateToVar (state), true);
}

void DrumSynthProcessor::tellHostAboutEdits (bool closing)
{
    if (restoring.load())
        return; // look again next time

    tellHostAboutKnobNames(); // before the values that belong to them
    const bool mouseIsDown = ! closing && juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown();
    for (auto* parameter : parameters)
        parameter->tellHost (mouseIsDown);

    // Engines, steps and names: a few times a second is enough.
    if (mouseIsDown || (! closing && ++ticksSinceStateCheck < 10))
        return;
    ticksSinceStateCheck = 0;

    const bool wasRestored = restored.exchange (false); // the host knows about that
    if (auto now = describeUnautomatedState(); now != knownState)
    {
        knownState = std::move (now);
        if (wasRestored)
            return;
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }
}

juce::AudioProcessorEditor* DrumSynthProcessor::createEditor()
{
    return new DrumSynthEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DrumSynthProcessor();
}
