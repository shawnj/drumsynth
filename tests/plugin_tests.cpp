// Tests for the plugin's processor, played the way a host does it.

#include "plugin/PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <thread>

static int failures = 0;

#define CHECK(cond)                                                       \
    do                                                                    \
    {                                                                     \
        if (! (cond))                                                     \
        {                                                                 \
            std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (false)

static bool near (double a, double b, double eps = 1e-3) { return std::abs (a - b) < eps; }

constexpr double rate = 48000.0;
constexpr int blockSize = 480;

// A host with a transport that runs from beat 0.
struct Host final : private juce::AudioPlayHead
{
    explicit Host (DrumSynthProcessor& p, bool allOutputs = false) : processor (p)
    {
        if (allOutputs)
            CHECK (processor.enableAllBuses());
        processor.setPlayHead (this);
        processor.setRateAndBufferSizeDetails (rate, blockSize);
        processor.prepareToPlay (rate, blockSize);
    }

    ~Host() override { processor.setPlayHead (nullptr); }

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setBpm (bpm);
        info.setPpqPosition (beat);
        return info;
    }

    // Runs numBlocks and returns every output channel.
    juce::AudioBuffer<float> run (int numBlocks, juce::MidiBuffer midi = {})
    {
        juce::AudioBuffer<float> all (processor.getTotalNumOutputChannels(), numBlocks * blockSize);
        for (int b = 0; b < numBlocks; ++b)
        {
            juce::AudioBuffer<float> block (all.getNumChannels(), blockSize);
            processor.processBlock (block, midi);
            midi.clear();
            for (int ch = 0; ch < all.getNumChannels(); ++ch)
                all.copyFrom (ch, b * blockSize, block, ch, 0, blockSize);
            if (playing)
                beat += blockSize * bpm / 60.0 / rate;
        }
        return all;
    }

    DrumSynthProcessor& processor;
    bool playing = false;
    double bpm = 120.0, beat = 0.0;
};

static juce::AudioProcessorParameter* parameter (DrumSynthProcessor& p, const juce::String& id)
{
    for (auto* candidate : p.getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (candidate); withId != nullptr && withId->paramID == id)
            return candidate;
    CHECK (false);
    return nullptr;
}

static juce::MidiBuffer note (int number, float velocity = 1.0f, int channel = 1, int offset = 0)
{
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (channel, number, velocity), offset);
    return midi;
}

// First frame that is not silent, or -1.
static int firstSound (const juce::AudioBuffer<float>& b, int ch = 0)
{
    for (int i = 0; i < b.getNumSamples(); ++i)
        if (std::abs (b.getSample (ch, i)) > 1.0e-6f)
            return i;
    return -1;
}

static void testFollowsTransport()
{
    DrumSynthProcessor p;
    Host host (p);
    p.session.setPattern (0, drumsynth::NoteValue::quarter, 4, 0b0010u); // beat 2 of the bar

    CHECK (firstSound (host.run (100)) == -1); // stopped: silent

    host.playing = true;
    auto out = host.run (100); // one second = 2 beats
    CHECK (std::abs (firstSound (out) - 24000) < 10);
    CHECK (near (p.session.getBpm(), 120.0));
    CHECK (p.session.takeOutputPeak() > 0.1f);

    // Stopping the host cuts the sound.
    host.beat = 1.0;
    host.run (2);
    host.playing = false;
    out = host.run (10);
    CHECK (near (out.getMagnitude (0, 1000, 3000), 0.0));

    // At another tempo the step moves with the beat, and swing applies.
    host.bpm = 60.0;
    host.beat = 0.0;
    host.playing = true;
    CHECK (std::abs (firstSound (host.run (110)) - 48000) < 10);
    host.playing = false;
    host.run (10);
    p.session.sequencer.setSwing (0, 75.0);
    host.beat = 0.0;
    host.playing = true;
    CHECK (std::abs (firstSound (host.run (160)) - 72000) < 10);
    host.playing = false;
    host.run (10);

    // Pattern off: only MIDI plays.
    p.session.sequencer.setPatternOn (false);
    host.beat = 0.0;
    host.playing = true;
    CHECK (firstSound (host.run (160)) == -1);
    const int first = firstSound (host.run (1, note (36, 1.0f, 3, 123)));
    CHECK (first >= 123 && first < 133);
}

static void testMidi()
{
    DrumSynthProcessor p;
    Host host (p);
    drumsynth::MidiMap map;
    map.channel = 10;
    map.notes[1] = 60;
    p.session.setMidiMap (map);

    auto play = [&] (int channel, int number, float velocity)
    {
        const float peak = host.run (4, note (number, velocity, channel)).getMagnitude (0, 0, 4 * blockSize);
        p.reset();
        host.run (5);
        return peak;
    };
    const float loud = play (10, 60, 1.0f);
    CHECK (loud > 0.1f);
    CHECK (near (play (10, 60, 0.5f) / loud, 0.375, 0.05)); // the velocity curve
    CHECK (play (10, 37, 1.0f) < 1.0e-6f);
    CHECK (play (1, 60, 1.0f) < 1.0e-6f);

    // Drums are one-shots: note-offs do not cut them, All Sound Off does.
    p.session.engine.setSound (1, { drumsynth::EngineType::sub, drumsynth::defaultParams (drumsynth::EngineType::sub) });
    host.run (2, note (60, 1.0f, 10));
    juce::MidiBuffer off;
    off.addEvent (juce::MidiMessage::noteOff (10, 60), 0);
    off.addEvent (juce::MidiMessage::allNotesOff (10), 1);
    CHECK (host.run (4, off).getMagnitude (0, blockSize, 3 * blockSize) > 0.1f);
    off.clear();
    off.addEvent (juce::MidiMessage::allSoundOff (10), 0);
    CHECK (host.run (4, off).getMagnitude (0, blockSize, 3 * blockSize) < 1.0e-6f);
}

static void testTrackOutputs()
{
    DrumSynthProcessor p;
    CHECK (p.getBusCount (false) == 7);
    CHECK (p.getTotalNumOutputChannels() == 2); // only the main one until the host asks for more

    p.setOwnOutput (2, true);
    {
        Host host (p); // this host does not use track 3's output: it stays in the mix
        CHECK (firstSound (host.run (2, note (38))) >= 0);
    }

    Host host (p, true);
    CHECK (p.getTotalNumOutputChannels() == 14);
    auto out = host.run (30, note (38));
    CHECK (firstSound (out, 0) == -1 && firstSound (out, 1) == -1);
    CHECK (firstSound (out, 6) >= 0 && firstSound (out, 7) >= 0);
    out = host.run (30, note (36)); // track 1 has not been sent to its own output
    CHECK (firstSound (out, 0) >= 0 && firstSound (out, 2) == -1);
}

static void testParameters()
{
    DrumSynthProcessor p;
    CHECK (p.getParameters().size() == 18 * drumsynth::kNumTracks + 9);

    // Every parameter reads back what was set, and starts at its default, with
    // each engine on the tracks.
    for (int e = 0; e < drumsynth::kNumEngines; ++e)
    {
        const auto type = (drumsynth::EngineType) e;
        for (int i = 0; i < drumsynth::kNumTracks; ++i)
            p.session.engine.setEngine (i, type);

        for (auto* param : p.getParameters())
        {
            if (param->getName (100).contains ("unused"))
            {
                param->setValue (0.7f);
                CHECK (near (param->getValue(), 0.0) && param->getText (0.0f, 64) == "-");
                continue;
            }
            CHECK (near (param->getValue(), param->getDefaultValue()));
            for (const float v : { 0.0f, 1.0f, 0.3f })
            {
                param->setValue (v);
                if (param->isDiscrete())
                {
                    const float steps = (float) (param->getNumSteps() - 1);
                    CHECK (near (param->getValue(), std::round (v * steps) / steps, 0.01));
                }
                else
                {
                    CHECK (near (param->getValue(), v, 0.11)); // Claps has only six values
                }
                // Text converts back to the same value.
                const auto text = param->getText (param->getValue(), 64);
                if (! near (param->getValueForText (text), param->getValue(), 0.011))
                    std::printf ("%s: %s gives %f, not %f\n", param->getName (64).toRawUTF8(), text.toRawUTF8(),
                                 (double) param->getValueForText (text), (double) param->getValue());
                CHECK (near (param->getValueForText (text), param->getValue(), 0.011));
            }
            param->setValue (param->getDefaultValue());
        }
    }

    // They control the same thing as the window.
    parameter (p, "t4_mute")->setValue (1.0f);
    CHECK (p.session.isMuted (3));
    p.session.engine.setVolumeDb (3, -60.0f);
    CHECK (near (parameter (p, "t4_volume")->getValue(), 0.0));
    p.session.engine.setEngine (0, drumsynth::EngineType::kick);
    parameter (p, "t1_knob1")->setValue (1.0f);
    CHECK (near (p.session.engine.getParam (0, 0), 150.0));
    CHECK (parameter (p, "t1_knob1")->getText (1.0f, 64) == "150 Hz");
}

// Counts what a host hears about parameters.
struct HostListener final : juce::AudioProcessorListener
{
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++begins; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { ++ends; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override
    {
        dirty += d.nonParameterStateChanged ? 1 : 0;
        renamed += d.parameterInfoChanged ? 1 : 0;
    }
    int changes = 0, begins = 0, ends = 0, dirty = 0, renamed = 0;
};

static void testTellsHostAboutEdits()
{
    DrumSynthProcessor p;
    HostListener host;
    p.addListener (&host);

    p.tellHostAboutEdits (true);
    CHECK (host.changes == 0 && host.dirty == 0);

    p.session.engine.setVolumeDb (0, -6.0f); // in the window
    p.tellHostAboutEdits (true);
    CHECK (host.changes == 1 && host.begins == 1 && host.ends == 1 && host.dirty == 0);

    parameter (p, "t1_pan")->setValue (0.9f); // by the host: nothing to tell
    parameter (p, "reverbSize")->setValue (0.9f);
    p.tellHostAboutEdits (true);
    CHECK (host.changes == 1 && host.dirty == 0);

    p.session.setPattern (0, drumsynth::NoteValue::sixteenth, 16, 1u);
    p.tellHostAboutEdits (true);
    p.tellHostAboutEdits (true);
    CHECK (host.changes == 1 && host.dirty == 1 && host.renamed == 0);

    // Another engine: its knobs have other names.
    CHECK (parameter (p, "t1_knob2")->getName (64) == "T1 Decay");
    p.session.engine.setEngine (0, drumsynth::EngineType::fm);
    p.tellHostAboutEdits (true);
    CHECK (parameter (p, "t1_knob2")->getName (64) == "T1 Ratio");
    CHECK (host.renamed == 1 && host.dirty == 2);

    // Restoring a state is the host's own doing.
    const int changes = host.changes;
    juce::MemoryBlock state;
    DrumSynthProcessor().getStateInformation (state);
    p.setStateInformation (state.getData(), (int) state.getSize());
    p.tellHostAboutEdits (true);
    CHECK (host.changes == changes && host.dirty == 2 && host.renamed == 2);
    p.removeListener (&host);
}

static void testSaveAndRestore()
{
    juce::MemoryBlock state;
    {
        DrumSynthProcessor p;
        p.session.engine.setEngine (0, drumsynth::EngineType::cowbell);
        p.session.engine.setParam (0, 0, 777.0f);
        p.session.setPattern (0, drumsynth::NoteValue::eighth, 8, 0x55u);
        p.session.sequencer.setSwing (0, 60.0);
        p.session.engine.setVolumeDb (0, -3.0f);
        p.session.engine.setReverbSend (0, 0.5f);
        p.session.setSoloed (0, true);
        p.session.setTrackName (0, "Bell");
        p.session.sequencer.setPatternOn (false);
        drumsynth::MidiMap map;
        map.channel = 4;
        map.notes[5] = 99;
        p.session.setMidiMap (map);
        p.setOwnOutput (5, true);
        p.editorWidth = 900;
        p.getStateInformation (state);
    }

    DrumSynthProcessor p;
    p.setStateInformation (state.getData(), (int) state.getSize());
    const auto lane = p.session.getLane (0);
    CHECK (p.session.engine.getEngine (0) == drumsynth::EngineType::cowbell && near (p.session.engine.getParam (0, 0), 777.0));
    CHECK (lane.noteValue == drumsynth::NoteValue::eighth && lane.numSteps == 8 && lane.stepMask == 0x55u && lane.name == "Bell");
    CHECK (near (p.session.sequencer.getSwing (0), 60.0) && near (p.session.engine.getVolumeDb (0), -3.0));
    CHECK (near (p.session.engine.getReverbSend (0), 0.5) && p.session.isSoloed (0));
    CHECK (! p.session.sequencer.isPatternOn());
    CHECK (p.session.getMidiMap().channel == 4 && p.session.getMidiMap().notes[5] == 99);
    CHECK (p.hasOwnOutput (5) && ! p.hasOwnOutput (0));
    CHECK (p.editorWidth == 900);

    // Saving again gives the same bytes.
    juce::MemoryBlock again;
    p.getStateInformation (again);
    CHECK (again == state);

    // Rubbish, and states cut short anywhere, must not crash or change anything.
    juce::MemoryBlock rubbish (64, true);
    p.setStateInformation (rubbish.getData(), (int) rubbish.getSize());
    p.setStateInformation (nullptr, 0);
    for (size_t size = 0; size + 2 < state.getSize(); size += state.getSize() / 200 + 1)
        p.setStateInformation (state.getData(), (int) size);
    CHECK (p.session.getLane (0).name == "Bell");
}

static void testRestoringOnAnotherThread()
{
    // Hosts may do this while the audio runs and the window is open.
    DrumSynthProcessor source, p;
    source.session.setPattern (0, drumsynth::NoteValue::sixteenth, 16, 0xffffu);
    juce::MemoryBlock state;
    source.getStateInformation (state);

    std::atomic<bool> done { false };
    std::thread restorer ([&]
    {
        for (int i = 0; i < 50; ++i)
        {
            p.setStateInformation (state.getData(), (int) state.getSize());
            juce::MemoryBlock saved;
            p.getStateInformation (saved);
        }
        done = true;
    });

    Host host (p);
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    host.playing = true;
    while (! done)
    {
        host.run (1);
        p.tellHostAboutEdits();
    }
    restorer.join();
    CHECK (host.run (20).getMagnitude (0, 0, 20 * blockSize) > 0.1f);
}

static void testWindowSize()
{
    DrumSynthProcessor p;
    {
        const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        CHECK (editor->getWidth() == 1100 && editor->getHeight() == 860);
        editor->setSize (880, 688);
    }
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor()); // reopened
    CHECK (editor->getWidth() == 880 && editor->getHeight() == 688);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    testFollowsTransport();
    testMidi();
    testTrackOutputs();
    testParameters();
    testTellsHostAboutEdits();
    testSaveAndRestore();
    testRestoringOnAnotherThread();
    testWindowSize();

    if (failures == 0)
        std::printf ("All plugin tests passed\n");

    return failures == 0 ? 0 : 1;
}
