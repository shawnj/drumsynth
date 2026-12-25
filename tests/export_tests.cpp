// Tests for the offline pattern exporter and the synth engine (needs JUCE for
// the file writers).

#include "engine/PatternExporter.h"

#include <cmath>
#include <cstdio>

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

static bool near (double a, double b, double eps = 1e-4) { return std::abs (a - b) < eps; }

constexpr double rate = 48000.0;  // at 120 BPM a sixteenth is exactly 6000 frames
constexpr int sixteenth = 6000;

using drumsynth::EngineType;

// A short closed hat (about 3200 frames, well inside a sixteenth).
static drumsynth::TrackSound closedHat()
{
    return { EngineType::hat, drumsynth::defaultParams (EngineType::hat) };
}

static drumsynth::TrackSound withParam (drumsynth::TrackSound sound, const char* id, float value)
{
    sound.params[(size_t) drumsynth::paramIndex (sound.engine, id)] = value;
    return sound;
}

static exporter::Track makeTrack (drumsynth::TrackSound sound, uint32_t mask, int steps,
                                  drumsynth::NoteValue nv = drumsynth::NoteValue::sixteenth)
{
    exporter::Track t;
    t.sound = sound;
    t.stepMask = mask;
    t.numSteps = steps;
    t.noteValue = nv;
    return t;
}

static std::vector<float> hitOf (const drumsynth::TrackSound& sound)
{
    return drumsynth::renderHit (sound.engine, sound.params, rate, 10.0);
}

static bool silent (const juce::AudioBuffer<float>& b, int start, int end)
{
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = start; i < end; ++i)
            if (std::abs (b.getSample (ch, i)) > 1.0e-6f)
                return false;
    return true;
}

// Index of the first non-silent frame at or after `from`, or -1.
static int firstSound (const juce::AudioBuffer<float>& b, int from)
{
    for (int i = from; i < b.getNumSamples(); ++i)
        if (std::abs (b.getSample (0, i)) > 1.0e-6f || std::abs (b.getSample (1, i)) > 1.0e-6f)
            return i;
    return -1;
}

static void testHitsLandOnTheGrid()
{
    const auto hat = hitOf (closedHat());
    CHECK (hat.size() > 1000 && hat.size() < 4000);

    exporter::Pattern p;
    p.bpm = 120.0;
    p.tracks[0] = makeTrack (closedHat(), 0b00010001u, 8); // steps 1 and 5 of 8 sixteenths

    exporter::Options o;
    o.sampleRate = rate;
    CHECK (exporter::lengthInSixteenths (p, o) == 8);
    CHECK (exporter::lengthInFrames (p, o) == 8 * sixteenth);

    const auto b = exporter::renderToBuffer (p, rate, exporter::lengthInFrames (p, o));
    CHECK (b.getNumChannels() == 2);
    CHECK (b.getNumSamples() == 8 * sixteenth);
    CHECK (firstSound (b, 0) == 0);
    CHECK (silent (b, (int) hat.size(), 4 * sixteenth));
    CHECK (firstSound (b, (int) hat.size()) == 4 * sixteenth);
    CHECK (silent (b, 4 * sixteenth + (int) hat.size(), b.getNumSamples()));
}

static void testSwingApplies()
{
    // Steps 1 and 2 of 8 sixteenths at 75% swing: step 2 moves half a
    // sixteenth later. Swing never moves a hit past the end of the cycle.
    const auto hat = hitOf (closedHat());

    exporter::Pattern p;
    p.bpm = 120.0;
    p.tracks[0] = makeTrack (closedHat(), 0b10000011u, 8);
    p.tracks[0].swing = 75.0;

    exporter::Options o;
    o.sampleRate = rate;
    CHECK (exporter::lengthInFrames (p, o) == 8 * sixteenth);

    const auto b = exporter::renderToBuffer (p, rate, exporter::lengthInFrames (p, o));
    CHECK (firstSound (b, 0) == 0);
    CHECK (silent (b, (int) hat.size(), sixteenth + sixteenth / 2));
    CHECK (firstSound (b, (int) hat.size()) == sixteenth + sixteenth / 2);
    // Step 8 (odd) also swings: it starts half a step late, still inside the cycle.
    CHECK (firstSound (b, sixteenth + sixteenth / 2 + (int) hat.size()) == 7 * sixteenth + sixteenth / 2);
}

static void testExportMatchesTheSynth()
{
    // Each track of the default kit, exported at centre and 0 dB, is exactly
    // one hit of its engine: export plays the same voices as the app.
    for (int t = 0; t < drumsynth::kNumTracks; ++t)
    {
        const auto sound = drumsynth::defaultTrackSound (t);
        const auto hit = hitOf (sound);

        exporter::Pattern p;
        p.tracks[(size_t) t] = makeTrack (sound, 1u, 32); // one hit in two bars
        const auto b = exporter::renderToBuffer (p, rate, 32 * sixteenth);

        float worst = 0.0f;
        for (size_t i = 0; i < hit.size() && i < (size_t) b.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                worst = juce::jmax (worst, std::abs (b.getSample (ch, (int) i) - hit[i]));
        CHECK (worst < 1.0e-5f);
        CHECK (silent (b, (int) hit.size(), b.getNumSamples()));
    }
}

static void testMixSettingsApply()
{
    const auto snare = drumsynth::defaultTrackSound (1);
    const auto hit = hitOf (snare);

    exporter::Pattern p;
    p.tracks[0] = makeTrack (snare, 1u, 16);
    p.tracks[0].volumeDb = -6.0f;
    p.tracks[0].pan = -1.0f; // hard left

    auto b = exporter::renderToBuffer (p, rate, 16 * sixteenth);
    const auto expectedLeft = drumsynth::trackGains (-6.0f, -1.0f).left;
    CHECK (near (b.getSample (0, 100), expectedLeft * hit[100], 1e-4));
    CHECK (std::abs (b.getSample (1, 100)) < 1e-4f);

    // Muted lanes are left out.
    p.tracks[0].muted = true;
    b = exporter::renderToBuffer (p, rate, 16 * sixteenth);
    CHECK (silent (b, 0, b.getNumSamples()));

    // A low-pass filter takes the snare's wires away.
    auto energy = [] (const juce::AudioBuffer<float>& buffer)
    {
        double e = 0.0;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            e += (double) buffer.getSample (0, i) * buffer.getSample (0, i);
        return e;
    };
    p.tracks[0] = makeTrack (snare, 1u, 16);
    const auto dry = exporter::renderToBuffer (p, rate, 16 * sixteenth);
    p.tracks[0].filterType = drumsynth::FilterType::lowPass;
    p.tracks[0].filterCutoff = 100.0f;
    const auto wet = exporter::renderToBuffer (p, rate, 16 * sixteenth);
    CHECK (energy (wet) < energy (dry) * 0.25);

    // The engine's own settings apply: a longer decay rings longer.
    p.tracks[0] = makeTrack (withParam (closedHat(), "decay", 0.5f), 1u, 16);
    b = exporter::renderToBuffer (p, rate, 16 * sixteenth);
    CHECK (firstSound (b, 4 * sixteenth) == 4 * sixteenth);
}

static void testCycleAndBars()
{
    exporter::Pattern p;
    p.tracks[0] = makeTrack (closedHat(), 1u, 16);                                  // 16 sixteenths
    p.tracks[1] = makeTrack (closedHat(), 1u, 3, drumsynth::NoteValue::quarter);    // 12 sixteenths
    exporter::Options o;
    CHECK (exporter::lengthInSixteenths (p, o) == 48);

    // A muted lane, or one with no steps, does not stretch the cycle.
    p.tracks[2] = makeTrack (closedHat(), 1u, 5, drumsynth::NoteValue::eighth);
    p.tracks[2].muted = true;
    p.tracks[3].numSteps = 7;
    CHECK (exporter::lengthInSixteenths (p, o) == 48);

    // Every lane hits again at the start of the second cycle.
    const auto b = exporter::renderToBuffer (p, rate, 2 * 48 * sixteenth);
    CHECK (firstSound (b, 12 * sixteenth + 4000) == 16 * sixteenth); // lane 1 again (12 is lane 2's second hit)
    CHECK (silent (b, 36 * sixteenth + 4000, 48 * sixteenth));        // lane 2's last hit of the cycle is at 36
    CHECK (firstSound (b, 36 * sixteenth + 4000) == 48 * sixteenth);  // both lanes start again together

    o.bars = 3;
    CHECK (exporter::lengthInSixteenths (p, o) == 48);
    o.bars = 999;
    CHECK (exporter::lengthInSixteenths (p, o) == drumsynth::kMaxExportSixteenths);

    // Nothing sounding: one bar.
    exporter::Pattern empty;
    o.bars = 0;
    CHECK (exporter::lengthInSixteenths (empty, o) == 16);

    // BPM sets the length: 90 BPM, 1 bar at 44.1 kHz = 2.666.. s.
    empty.bpm = 90.0;
    o.sampleRate = 44100.0;
    CHECK (exporter::lengthInFrames (empty, o) == 117600);
}

static void testStemsSumToMix()
{
    exporter::Pattern p;
    p.tracks[0] = makeTrack (drumsynth::defaultTrackSound (0), 0b0101u, 4);
    p.tracks[4] = makeTrack (drumsynth::defaultTrackSound (4), 0b0110u, 4);
    p.tracks[4].pan = 0.5f;
    p.tracks[5] = makeTrack (drumsynth::defaultTrackSound (5), 0b1111u, 4, drumsynth::NoteValue::eighth);
    p.tracks[5].volumeDb = 3.0f;

    const int len = 16 * sixteenth;
    const auto mix = exporter::renderToBuffer (p, rate, len);
    juce::AudioBuffer<float> sum (2, len);
    sum.clear();
    for (int t : { 0, 4, 5 })
    {
        const auto stem = exporter::renderToBuffer (p, rate, len, false, t);
        CHECK (stem.getNumSamples() == len);
        CHECK (! silent (stem, 0, len));
        for (int ch = 0; ch < 2; ++ch)
            sum.addFrom (ch, 0, stem, ch, 0, len);
    }

    float worst = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < len; ++i)
            worst = juce::jmax (worst, std::abs (sum.getSample (ch, i) - mix.getSample (ch, i)));
    CHECK (worst < 1.0e-5f);
}

static void testSoloApplies()
{
    exporter::Pattern p;
    p.tracks[0] = makeTrack (closedHat(), 1u, 16);      // hits at step 1
    p.tracks[1] = makeTrack (closedHat(), 0b10000u, 16); // hits at step 5
    p.tracks[2] = makeTrack (closedHat(), 1u, 3, drumsynth::NoteValue::quarter);
    const int len = 16 * sixteenth;

    // Solo track 2: track 1 is left out of the mix.
    p.tracks[1].soloed = true;
    CHECK (p.anySoloed());
    CHECK (! p.sounds (0));
    CHECK (p.sounds (1));
    CHECK (! p.sounds (2));
    auto b = exporter::renderToBuffer (p, rate, len);
    CHECK (silent (b, 0, 4 * sixteenth));
    CHECK (firstSound (b, 0) == 4 * sixteenth);

    // A track silenced by solo does not stretch the cycle (track 3 would make it 48).
    exporter::Options o;
    CHECK (exporter::lengthInSixteenths (p, o) == 16);

    // Mute wins over solo.
    p.tracks[1].muted = true;
    CHECK (! p.sounds (1));
    b = exporter::renderToBuffer (p, rate, len);
    CHECK (silent (b, 0, len));
}

static void testRingOut()
{
    const auto openHat = drumsynth::defaultTrackSound (3);
    const auto hitLength = (int) hitOf (openHat).size();
    CHECK (hitLength > 20000);

    exporter::Pattern p;
    p.tracks[0] = makeTrack (openHat, 0b1000u, 4); // last step of 4, rings past the end
    const int len = 4 * sixteenth;

    const auto tight = exporter::renderToBuffer (p, rate, len, false);
    CHECK (tight.getNumSamples() == len);

    const auto rung = exporter::renderToBuffer (p, rate, len, true);
    CHECK (rung.getNumSamples() >= 3 * sixteenth + hitLength);
    CHECK (rung.getNumSamples() < 3 * sixteenth + hitLength + 600);
    CHECK (silent (rung, 3 * sixteenth + hitLength, rung.getNumSamples()));
}

static void testWritesFiles()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("drumsynth-export-test-" + juce::String (juce::Random::getSystemRandom().nextInt64()));
    dir.createDirectory();

    exporter::Pattern p;
    p.tracks[0] = makeTrack (closedHat(), 1u, 16);
    p.tracks[0].name = "Kick";
    p.tracks[1] = makeTrack (closedHat(), 0b10u, 16);
    p.tracks[1].name = "Sn/are"; // not a legal file name character
    p.tracks[2] = makeTrack (closedHat(), 0u, 16); // no steps: no stem
    p.tracks[2].name = "Unused";

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    {
        exporter::Options o;
        o.format = exporter::Format::wav;
        o.bitDepth = 24;
        o.sampleRate = 48000.0;
        o.stems = true;

        exporter::Result r;
        CHECK (exporter::exportPattern (p, o, dir.getChildFile ("Beat"), r).isEmpty());
        CHECK (! r.cancelled);
        CHECK (r.files.size() == 3);
        CHECK (r.files[0] == dir.getChildFile ("Beat.wav"));
        CHECK (r.files[1].getFileName() == "Beat - 1 Kick.wav");
        CHECK (r.files[2].getFileName().startsWith ("Beat - 2 Sn"));
        CHECK (r.peak > 0.2f && r.peak < 1.0f);
        CHECK (! r.clipped (o));

        for (const auto& f : r.files)
        {
            CHECK (f.existsAsFile());
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
            CHECK (reader != nullptr);
            if (reader == nullptr)
                continue;
            CHECK (juce::approximatelyEqual (reader->sampleRate, 48000.0));
            CHECK (reader->bitsPerSample == 24);
            CHECK (reader->numChannels == 2);
            CHECK (reader->lengthInSamples == 16 * sixteenth);
        }

        // Exporting again replaces the files rather than appending to them.
        CHECK (exporter::exportPattern (p, o, dir.getChildFile ("Beat.wav"), r).isEmpty());
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (dir.getChildFile ("Beat.wav")));
        CHECK (reader != nullptr && reader->lengthInSamples == 16 * sixteenth);
    }

    {
        exporter::Options o;
        o.format = exporter::Format::aiff;
        o.bitDepth = 16;
        o.sampleRate = 44100.0;
        o.bars = 2;

        exporter::Result r;
        const auto error = exporter::exportPattern (p, o, dir.getChildFile ("Beat.wav"), r);
        if (error.isNotEmpty())
            std::printf ("%s\n", error.toRawUTF8());
        CHECK (error.isEmpty());
        CHECK (r.files.size() == 1);
        CHECK (r.files[0].getFileName() == "Beat.aif");

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (r.files[0]));
        CHECK (reader != nullptr);
        if (reader != nullptr)
        {
            CHECK (reader->getFormatName().containsIgnoreCase ("AIFF"));
            CHECK (juce::approximatelyEqual (reader->sampleRate, 44100.0));
            CHECK (reader->bitsPerSample == 16);
            CHECK (reader->lengthInSamples == 2 * 88200); // 2 bars at 120 BPM = 4 s
        }
    }

    {
        // Loud enough to clip in an integer format, but not in 32-bit float.
        exporter::Pattern loud;
        loud.tracks[0] = makeTrack (drumsynth::defaultTrackSound (0), 1u, 16);
        loud.tracks[1] = makeTrack (drumsynth::defaultTrackSound (0), 1u, 16);
        loud.tracks[0].volumeDb = loud.tracks[1].volumeDb = drumsynth::kMaxVolumeDb;
        exporter::Options o;
        exporter::Result r;
        CHECK (exporter::exportPattern (loud, o, dir.getChildFile ("Loud"), r).isEmpty());
        CHECK (r.peak > 1.9f);
        CHECK (r.clipped (o));
        o.bitDepth = 32;
        CHECK (! r.clipped (o));
    }

    {
        // Cancelling removes the partly written files.
        exporter::Options o;
        o.stems = true;
        o.bars = 8;
        exporter::Result r;
        const auto error = exporter::exportPattern (p, o, dir.getChildFile ("Cancelled"), r,
                                                    [] (double progress) { return progress < 0.5; });
        CHECK (error.isEmpty());
        CHECK (r.cancelled);
        CHECK (r.files.isEmpty());
        CHECK (! dir.getChildFile ("Cancelled.wav").exists());
        CHECK (! dir.getChildFile ("Cancelled - 1 Kick.wav").exists());
    }

    dir.deleteRecursively();
}

static void testSilencingCutsRingingSound()
{
    // Muting or soloing another lane cuts a sound that is already playing
    // straight away, rather than letting it ring to its end.
    SynthEngine engine;
    engine.setSound (0, withParam (closedHat(), "decay", 2.0f));
    engine.prepare (rate);
    engine.trigger (0, 1.0f);

    juce::AudioBuffer<float> out (2, 2048);
    auto renderBlock = [&] (int start)
    {
        float* ptrs[] { out.getWritePointer (0, start), out.getWritePointer (1, start) };
        engine.render (ptrs, 2, 512);
    };

    out.clear();
    renderBlock (0);
    CHECK (! silent (out, 0, 512));
    CHECK (engine.getFramesPlayed (0) == 512);

    engine.setSilenced (0, true);
    renderBlock (512);
    CHECK (silent (out, 512 + 200, 1024)); // faded out within a few ms
    renderBlock (1024);
    CHECK (silent (out, 1024, 1536));
    CHECK (engine.getFramesPlayed (0) == -1);

    // While silenced, a new hit (e.g. a MIDI pad) still plays.
    engine.trigger (0, 1.0f);
    renderBlock (1536);
    CHECK (! silent (out, 1536, 2048));
}

static void testEngineSettings()
{
    SynthEngine engine;

    // A new engine starts with the default kit.
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        CHECK (engine.getSound (i).engine == drumsynth::defaultTrackSound (i).engine);
        CHECK (engine.getSound (i).params == drumsynth::defaultTrackSound (i).params);
    }

    // Changing engine loads that engine's defaults.
    engine.setEngine (2, EngineType::cowbell);
    CHECK (engine.getEngine (2) == EngineType::cowbell);
    CHECK (engine.getSound (2).params == drumsynth::defaultParams (EngineType::cowbell));

    // Parameters are clamped to their range.
    const int tune = drumsynth::paramIndex (EngineType::cowbell, "tune");
    engine.setParam (2, tune, 1.0e9f);
    CHECK (juce::approximatelyEqual (engine.getParam (2, tune), 1200.0f));
    engine.setParam (2, tune, 700.0f);
    CHECK (juce::approximatelyEqual (engine.getParam (2, tune), 700.0f));

    // A new hit uses the settings as they are when it starts.
    engine.prepare (rate);
    engine.trigger (2, 1.0f);
    juce::AudioBuffer<float> out (2, 512);
    out.clear();
    engine.render (out.getArrayOfWritePointers(), 2, 512);
    const auto expected = drumsynth::renderHit (EngineType::cowbell, engine.getSound (2).params, rate);
    CHECK (near (out.getSample (0, 300), expected[300], 1e-5));
}

static void testSendsAndCrush()
{
    // One closed hat on the first of four sixteenths.
    exporter::Pattern dry;
    dry.tracks[0] = makeTrack (closedHat(), 0b0001u, 4);
    const int len = 4 * sixteenth;
    const auto hatLength = (int) hitOf (closedHat()).size();

    const auto plain = exporter::renderToBuffer (dry, rate, len);
    CHECK (silent (plain, hatLength + 10, len));

    // Delay at 1/16: the echo lands one sixteenth later, where the dry mix is silent.
    auto echoed = dry;
    echoed.tracks[0].delaySend = 1.0f;
    echoed.effects.delayTime = drumsynth::DelaySync::d16;
    const auto withDelay = exporter::renderToBuffer (echoed, rate, len);
    CHECK (silent (withDelay, hatLength + 10, sixteenth - 10));
    CHECK (firstSound (withDelay, hatLength + 10) >= sixteenth - 2);
    CHECK (firstSound (withDelay, hatLength + 10) <= sixteenth + 400);

    // The delay follows the tempo: at 60 BPM a sixteenth is twice as long.
    echoed.bpm = 60.0;
    const auto slow = exporter::renderToBuffer (echoed, rate, 2 * len);
    CHECK (silent (slow, hatLength + 10, 2 * sixteenth - 10));

    // Reverb: a tail after the hat, and ring-out waits for it.
    auto wet = dry;
    wet.tracks[0].reverbSend = 0.8f;
    const auto withReverb = exporter::renderToBuffer (wet, rate, len);
    CHECK (! silent (withReverb, hatLength + 10, len));
    const auto dryRung = exporter::renderToBuffer (dry, rate, len, true);
    const auto wetRung = exporter::renderToBuffer (wet, rate, len, true);
    CHECK (dryRung.getNumSamples() == len);
    CHECK (wetRung.getNumSamples() > len + sixteenth);

    // A muted track sends nothing.
    wet.tracks[0].muted = true;
    CHECK (silent (exporter::renderToBuffer (wet, rate, len), 0, len));

    // The bitcrusher changes the sound but keeps it in time.
    auto crushed = dry;
    crushed.tracks[0].crushBits = 3.0f;
    crushed.tracks[0].crushRate = 6000.0f;
    const auto crush = exporter::renderToBuffer (crushed, rate, len);
    bool differs = false;
    for (int i = 0; i < hatLength && ! differs; ++i)
        differs = std::abs (crush.getSample (0, i) - plain.getSample (0, i)) > 1.0e-3f;
    CHECK (differs);
    CHECK (firstSound (crush, 0) == firstSound (plain, 0));
}

static void testLongBlocksMatchShortOnes()
{
    // The engine renders long device blocks in chunks; the result must not
    // depend on the block size.
    exporter::Pattern p;
    p.tracks[0] = makeTrack (closedHat(), 0b0101u, 4);
    p.tracks[0].reverbSend = 0.5f;
    p.tracks[0].delaySend = 0.5f;

    auto renderWith = [&p] (int blockSize)
    {
        SynthEngine engine;
        drumsynth::Sequencer sequencer;
        engine.setSound (0, p.tracks[0].sound);
        engine.setSends (0, 0.5f, 0.5f);
        sequencer.setPattern (0, p.tracks[0].stepMask, 4, drumsynth::NoteValue::sixteenth);
        for (int i = 1; i < drumsynth::kNumTracks; ++i)
            sequencer.setMuted (i, true);
        sequencer.setBpm (120.0);
        engine.setBpm (120.0);
        engine.prepare (rate);
        sequencer.setPlaying (true);

        const int total = 8 * sixteenth;
        juce::AudioBuffer<float> out (2, total);
        out.clear();
        std::array<drumsynth::StepEvent, 64> events;
        for (int done = 0; done < total; done += blockSize)
        {
            const int n = std::min (blockSize, total - done);
            const int numEvents = sequencer.advance (rate, n, events.data(), (int) events.size());
            float* chans[2] { out.getWritePointer (0, done), out.getWritePointer (1, done) };
            engine.render (chans, 2, n, events.data(), numEvents);
        }
        return out;
    };

    const auto small = renderWith (256), big = renderWith (8192);
    float worst = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < small.getNumSamples(); ++i)
            worst = std::max (worst, std::abs (small.getSample (ch, i) - big.getSample (ch, i)));
    CHECK (worst < 1.0e-5f);
}

// --- What a plugin needs from the engine ------------------------------------

static void testNotesCarryVelocity()
{
    SynthEngine engine;
    engine.setSound (0, closedHat());
    engine.prepare (rate);

    juce::AudioBuffer<float> out (2, 4000);
    out.clear();
    const drumsynth::StepEvent soft { 300, 0, -1, 0.5f };
    engine.render (out.getArrayOfWritePointers(), 2, out.getNumSamples(), &soft, 1);

    const auto hit = drumsynth::renderHit (EngineType::hat, closedHat().params, rate, 1.0, 0.5f);
    const float centre = drumsynth::trackGains (0.0f, 0.0f).left;
    CHECK (silent (out, 0, 300));
    for (int i = 0; i < 1000; ++i)
        CHECK (near (out.getSample (0, 300 + i), hit[(size_t) i] * centre));
}

static void testTrackOutputs()
{
    // The same two hits, mixed together and with track 2 on its own output.
    auto play = [] (bool ownOutput, float send, juce::AudioBuffer<float>& main, juce::AudioBuffer<float>& own)
    {
        SynthEngine engine;
        engine.setSound (0, closedHat());
        engine.setSound (1, withParam (closedHat(), "tune", 7.0f));
        engine.setSends (1, send, 0.0f);
        engine.prepare (rate);

        for (auto* b : { &main, &own })
        {
            b->setSize (2, 3000); // longer than one of the engine's chunks
            b->clear();
        }
        SynthEngine::TrackOuts outs;
        if (ownOutput)
            outs[1] = { own.getWritePointer (0), own.getWritePointer (1) };
        const drumsynth::StepEvent events[] { { 100, 0, 0 }, { 1500, 1, 0 } };
        engine.render (main.getArrayOfWritePointers(), 2, 3000, events, 2, &outs);
    };

    juce::AudioBuffer<float> mix, unused, main, own;
    play (false, 0.0f, mix, unused);
    play (true, 0.0f, main, own);
    CHECK (silent (unused, 0, 3000));
    CHECK (silent (own, 0, 1500) && firstSound (own, 0) >= 1500 && firstSound (own, 0) < 1510);
    CHECK (firstSound (main, 0) >= 100 && firstSound (main, 0) < 110);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 3000; ++i)
            CHECK (near (main.getSample (ch, i) + own.getSample (ch, i), mix.getSample (ch, i)));

    // Its reverb is shared, so that comes back in the main mix.
    juce::AudioBuffer<float> wetMain, wetOwn;
    play (true, 1.0f, wetMain, wetOwn);
    float added = 0.0f, ownChanged = 0.0f;
    for (int i = 0; i < 3000; ++i)
    {
        added = std::max (added, std::abs (wetMain.getSample (0, i) - main.getSample (0, i)));
        ownChanged = std::max (ownChanged, std::abs (wetOwn.getSample (0, i) - own.getSample (0, i)));
    }
    CHECK (added > 1.0e-4f && ownChanged < 1.0e-6f);
}

static void testChangeSendFx()
{
    // Only what differs is stored, so an edit never undoes someone else's.
    SynthEngine engine;
    const auto shown = engine.getSendFx();
    auto edited = shown;
    edited.delayTone = 0.9f;
    auto automated = shown;
    automated.reverbSize = 0.1f;
    automated.reverbType = drumsynth::ReverbType::plate;
    engine.setSendFx (automated);
    engine.changeSendFx (shown, edited);
    CHECK (near (engine.getSendFx().delayTone, 0.9) && near (engine.getSendFx().reverbSize, 0.1));
    CHECK (engine.getSendFx().reverbType == drumsynth::ReverbType::plate);
}

int main()
{
    testSendsAndCrush();
    testLongBlocksMatchShortOnes();
    testHitsLandOnTheGrid();
    testSwingApplies();
    testExportMatchesTheSynth();
    testMixSettingsApply();
    testCycleAndBars();
    testStemsSumToMix();
    testSoloApplies();
    testRingOut();
    testWritesFiles();
    testSilencingCutsRingingSound();
    testEngineSettings();
    testNotesCarryVelocity();
    testTrackOutputs();
    testChangeSendFx();

    if (failures == 0)
        std::printf ("All export tests passed\n");

    return failures == 0 ? 0 : 1;
}
