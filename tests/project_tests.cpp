// Save/load round trip for project files.

#include "PatternBars.h"
#include "project/Project.h"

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

static juce::File scratchFolder (const char* prefix)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile (juce::String (prefix) + juce::String (juce::Random::getSystemRandom().nextInt64()));
    dir.createDirectory();
    return dir;
}

static int param (drumsynth::EngineType type, const char* id)
{
    return drumsynth::paramIndex (type, id);
}

static void testRoundTrip()
{
    const auto scratch = scratchFolder ("drumsynth-project-test-");
    using drumsynth::EngineType;

    ProjectState state;
    state.bpm = 97.5;

    // Track 1: a tuned-down kick. Track 3: changed to a cowbell.
    state.tracks[0].sound.params[(size_t) param (EngineType::kick, "tune")] = 42.0f;
    state.tracks[0].sound.params[(size_t) param (EngineType::kick, "drive")] = 0.8f;
    state.tracks[0].noteValue = drumsynth::NoteValue::quarter;
    state.tracks[0].numSteps = 4;
    state.tracks[0].stepMask = 0b1011u;
    state.tracks[0].name = "Kick";
    state.tracks[1].swing = 66.0;
    state.tracks[2].swing = 75.0;

    state.tracks[2].sound = { EngineType::cowbell, drumsynth::defaultParams (EngineType::cowbell) };
    state.tracks[2].sound.params[(size_t) param (EngineType::cowbell, "decay")] = 1.2f;
    state.tracks[2].numSteps = 32;
    state.tracks[2].stepMask = 0x80000001u;
    state.tracks[2].muted = true;
    state.tracks[2].volumeDb = -12.5f;
    state.tracks[2].pan = 0.75f;
    state.tracks[2].filterType = drumsynth::FilterType::bandPass;
    state.tracks[2].filterCutoff = 2500.0f;
    state.tracks[2].filterResonance = 0.4f;
    state.tracks[2].name = "  Cow\nbell  "; // cleaned on save: one line, trimmed

    state.tracks[3].volumeDb = drumsynth::kMinVolumeDb; // silent
    state.tracks[3].pan = -1.0f;
    state.tracks[3].soloed = true;
    state.tracks[3].filterType = drumsynth::FilterType::highPass;

    const auto file = project::withExtension (scratch.getChildFile ("My Beat"));
    CHECK (file.getFileName() == "My Beat.drumsynth");
    CHECK (project::save (state, file).isEmpty());
    CHECK (file.existsAsFile());

    // The file is readable JSON with parameters by name.
    const auto json = file.loadFileAsString();
    CHECK (json.contains ("\"engine\": \"cowbell\""));
    CHECK (json.contains ("\"tune\": 42"));

    ProjectState back;
    CHECK (project::load (file, back).isEmpty());
    CHECK (juce::approximatelyEqual (back.bpm, 97.5));

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto& a = state.tracks[(size_t) i];
        const auto& b = back.tracks[(size_t) i];
        CHECK (a.sound.engine == b.sound.engine);
        for (size_t p = 0; p < a.sound.params.size(); ++p)
            CHECK (std::abs (a.sound.params[p] - b.sound.params[p]) < 1e-5f);
        CHECK (a.noteValue == b.noteValue);
        CHECK (a.numSteps == b.numSteps);
        CHECK (a.stepMask == b.stepMask);
        CHECK (juce::approximatelyEqual (a.swing, b.swing));
        CHECK (a.muted == b.muted);
        CHECK (a.soloed == b.soloed);
        CHECK (juce::approximatelyEqual (a.volumeDb, b.volumeDb));
        CHECK (juce::approximatelyEqual (a.pan, b.pan));
        CHECK (a.filterType == b.filterType);
        CHECK (juce::approximatelyEqual (a.filterCutoff, b.filterCutoff));
        CHECK (juce::approximatelyEqual (a.filterResonance, b.filterResonance));
    }

    CHECK (back.tracks[0].name == "Kick");
    CHECK (back.tracks[2].name == "Cow bell");
    CHECK (back.tracks[1].name.isEmpty());
    CHECK (project::displayTrackName (1, back.tracks[1].name) == "Track 2");

    // Saving again over the same file works.
    back.bpm = 140.0;
    CHECK (project::save (back, file).isEmpty());
    ProjectState again;
    CHECK (project::load (file, again).isEmpty());
    CHECK (juce::approximatelyEqual (again.bpm, 140.0));

    scratch.deleteRecursively();
}

static void testDefaultsAndRepairs()
{
    const auto scratch = scratchFolder ("drumsynth-project-repair-");

    // A new project is the default kit.
    ProjectState fresh;
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        CHECK (fresh.tracks[(size_t) i].sound.engine == drumsynth::defaultTrackSound (i).engine);

    // Hand-edited file: unknown engine, a missing and an out-of-range
    // parameter, an unknown parameter, a missing track, a wild BPM.
    const auto file = scratch.getChildFile ("odd.drumsynth");
    file.replaceWithText (R"({ "app": "DrumSynth", "version": 1, "bpm": 9999,
        "tracks": [
            { "engine": "theremin", "params": { "tune": 300 } },
            { "engine": "snare", "params": { "tune": 99999, "wobble": 3 } },
            { "engine": "clap", "params": { "claps": 2.6 } }
        ] })");

    ProjectState state;
    CHECK (project::load (file, state).isEmpty());
    CHECK (juce::approximatelyEqual (state.bpm, (double) drumsynth::kMaxBpm));

    // Unknown engine id: the track keeps its default engine.
    CHECK (state.tracks[0].sound.engine == drumsynth::EngineType::kick);
    // Out of range: clamped. Missing: the default.
    using drumsynth::EngineType;
    CHECK (state.tracks[1].sound.engine == EngineType::snare);
    CHECK (juce::approximatelyEqual (state.tracks[1].sound.params[(size_t) param (EngineType::snare, "tune")], 400.0f));
    CHECK (juce::approximatelyEqual (state.tracks[1].sound.params[(size_t) param (EngineType::snare, "snappy")],
                                     drumsynth::engineSpec (EngineType::snare).params[(size_t) param (EngineType::snare, "snappy")].def));
    // Whole-number parameters are rounded.
    CHECK (juce::approximatelyEqual (state.tracks[2].sound.params[(size_t) param (EngineType::clap, "claps")], 3.0f));
    // Tracks not in the file keep the default kit.
    CHECK (state.tracks[5].sound.engine == drumsynth::defaultTrackSound (5).engine);

    scratch.deleteRecursively();
}

static void testErrors()
{
    const auto scratch = scratchFolder ("drumsynth-project-errors-");
    ProjectState state;

    CHECK (project::load (scratch.getChildFile ("nothing.drumsynth"), state).isNotEmpty());

    const auto bad = scratch.getChildFile ("bad.drumsynth");
    bad.replaceWithText ("{ this is not json");
    CHECK (project::load (bad, state).isNotEmpty());

    const auto other = scratch.getChildFile ("other.drumsynth");
    other.replaceWithText (R"({ "app": "Sampler", "version": 1 })");
    CHECK (project::load (other, state).contains ("not a DrumSynth project"));

    const auto newer = scratch.getChildFile ("newer.drumsynth");
    newer.replaceWithText (R"({ "app": "DrumSynth", "version": 99 })");
    CHECK (project::load (newer, state).contains ("newer version"));

    // A folder in the way is refused.
    const auto folder = scratch.getChildFile ("folder.drumsynth");
    folder.createDirectory();
    CHECK (project::save (state, folder).isNotEmpty());

    // A failed load leaves the state alone.
    state.bpm = 133.0;
    CHECK (project::load (bad, state).isNotEmpty());
    CHECK (juce::approximatelyEqual (state.bpm, 133.0));

    scratch.deleteRecursively();
}

static void testTwoBarPatterns()
{
    // The bar count is not saved on its own: it comes back from the step
    // count and note value, so 2-bar lanes round-trip with bar 2 intact.
    const auto scratch = scratchFolder ("drumsynth-bars-");
    const auto file = scratch.getChildFile ("bars.drumsynth");

    ProjectState state;
    state.tracks[0].noteValue = drumsynth::NoteValue::sixteenth;
    state.tracks[0].numSteps = 32;
    state.tracks[0].stepMask = 0x80010001u; // bar 2 has the last step on
    state.tracks[1].noteValue = drumsynth::NoteValue::eighth;
    state.tracks[1].numSteps = 16;
    state.tracks[1].stepMask = 0x8101u;
    state.tracks[2].noteValue = drumsynth::NoteValue::quarter;
    state.tracks[2].numSteps = 8;
    state.tracks[2].stepMask = 0xa5u;
    state.tracks[3].noteValue = drumsynth::NoteValue::eighth;
    state.tracks[3].numSteps = 5; // custom
    state.tracks[3].stepMask = 0x15u;

    CHECK (project::save (state, file).isEmpty());
    ProjectState back;
    CHECK (project::load (file, back).isEmpty());

    for (int i = 0; i < 4; ++i)
    {
        CHECK (back.tracks[(size_t) i].numSteps == state.tracks[(size_t) i].numSteps);
        CHECK (back.tracks[(size_t) i].stepMask == state.tracks[(size_t) i].stepMask);
        CHECK (back.tracks[(size_t) i].noteValue == state.tracks[(size_t) i].noteValue);
    }

    CHECK (drumsynth::barsForSteps (back.tracks[0].numSteps, back.tracks[0].noteValue) == 2);
    CHECK (drumsynth::barsForSteps (back.tracks[1].numSteps, back.tracks[1].noteValue) == 2);
    CHECK (drumsynth::barsForSteps (back.tracks[2].numSteps, back.tracks[2].noteValue) == 2);
    CHECK (drumsynth::barsForSteps (back.tracks[3].numSteps, back.tracks[3].noteValue) == drumsynth::kCustomBars);
    CHECK (drumsynth::barsForSteps (back.tracks[4].numSteps, back.tracks[4].noteValue) == 1); // default lane

    scratch.deleteRecursively();
}

static void testNewSoundsAndEffects()
{
    const auto scratch = scratchFolder ("drumsynth-project-fx-");
    using drumsynth::EngineType;

    ProjectState state;
    state.tracks[0].sound = { EngineType::sub, drumsynth::defaultParams (EngineType::sub) };
    state.tracks[0].sound.params[(size_t) param (EngineType::sub, "decay")] = 2.5f;
    state.tracks[1].sound = { EngineType::rimshot, drumsynth::defaultParams (EngineType::rimshot) };
    state.tracks[2].sound = { EngineType::shaker, drumsynth::defaultParams (EngineType::shaker) };
    state.tracks[3].sound = { EngineType::clave, drumsynth::defaultParams (EngineType::clave) };
    state.tracks[4].sound = { EngineType::fm, drumsynth::defaultParams (EngineType::fm) };
    state.tracks[4].sound.params[(size_t) param (EngineType::fm, "ratio")] = 3.5f;

    state.tracks[1].crushBits = 6.5f;
    state.tracks[1].crushRate = 8000.0f;
    state.tracks[1].reverbSend = 0.4f;
    state.tracks[2].delaySend = 0.7f;

    state.effects.reverbType = drumsynth::ReverbType::gated;
    state.effects.reverbSize = 0.9f;
    state.effects.reverbTone = 0.2f;
    state.effects.reverbLevel = 0.5f;
    state.effects.delayTime = drumsynth::DelaySync::d16d;
    state.effects.delayFeedback = 0.6f;
    state.effects.delayTone = 0.3f;
    state.effects.delayLevel = 0.7f;

    const auto file = scratch.getChildFile ("fx.drumsynth");
    CHECK (project::save (state, file).isEmpty());
    const auto json = file.loadFileAsString();
    CHECK (json.contains ("\"version\": 2"));
    CHECK (json.contains ("\"engine\": \"sub\""));
    CHECK (json.contains ("\"time\": \"1/16d\""));
    CHECK (json.contains ("\"type\": \"gated\""));

    ProjectState back;
    CHECK (project::load (file, back).isEmpty());
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto& a = state.tracks[(size_t) i];
        const auto& b = back.tracks[(size_t) i];
        CHECK (a.sound.engine == b.sound.engine);
        for (size_t p = 0; p < a.sound.params.size(); ++p)
            CHECK (std::abs (a.sound.params[p] - b.sound.params[p]) < 1e-5f);
        CHECK (juce::approximatelyEqual (a.crushBits, b.crushBits));
        CHECK (juce::approximatelyEqual (a.crushRate, b.crushRate));
        CHECK (juce::approximatelyEqual (a.reverbSend, b.reverbSend));
        CHECK (juce::approximatelyEqual (a.delaySend, b.delaySend));
    }
    CHECK (back.effects == state.effects);

    scratch.deleteRecursively();
}

static void testVersionOneFilesStillLoad()
{
    const auto scratch = scratchFolder ("drumsynth-project-v1-");

    // Saved by DrumSynth 0.1: no crush, sends or effects anywhere.
    const auto file = scratch.getChildFile ("old.drumsynth");
    file.replaceWithText (R"({ "app": "DrumSynth", "version": 1, "bpm": 100,
        "tracks": [
            { "engine": "kick", "params": { "tune": 48 }, "noteValue": 16, "steps": 16, "pattern": "1111",
              "muted": false, "soloed": false, "volumeDb": -3, "pan": 0, "filterType": "lowpass",
              "filterCutoffHz": 800, "filterResonance": 0.2 },
            { "engine": "snare", "params": {}, "pattern": "1010" }
        ] })");

    ProjectState state;
    CHECK (project::load (file, state).isEmpty());
    CHECK (state.tracks[0].sound.engine == drumsynth::EngineType::kick);
    CHECK (state.tracks[0].stepMask == 0x1111u);
    CHECK (state.tracks[0].filterType == drumsynth::FilterType::lowPass);

    // Everything new is off, so the project sounds as it did.
    for (const auto& t : state.tracks)
    {
        CHECK (! drumsynth::crushBitsOn (t.crushBits));
        CHECK (! drumsynth::crushRateOn (t.crushRate));
        CHECK (juce::exactlyEqual (t.reverbSend, 0.0f));
        CHECK (juce::exactlyEqual (t.delaySend, 0.0f));
        CHECK (juce::exactlyEqual (t.swing, drumsynth::kStraightSwing));
    }
    CHECK (state.effects == drumsynth::SendFxSettings {});
    CHECK (state.effects.reverbType == drumsynth::ReverbType::hall);

    // Bad values in a newer file are repaired.
    const auto odd = scratch.getChildFile ("odd.drumsynth");
    odd.replaceWithText (R"({ "app": "DrumSynth", "version": 2,
        "tracks": [ { "engine": "fm", "crushBits": 0.5, "crushRateHz": 1e9, "reverbSend": 7, "delaySend": -2, "swing": 99 },
                    { "engine": "kick", "swing": 10 } ],
        "reverb": { "size": 5, "tone": "loud" },
        "delay": { "time": "1/7", "feedback": 3 } })");
    CHECK (project::load (odd, state).isEmpty());
    CHECK (state.tracks[0].sound.engine == drumsynth::EngineType::fm);
    CHECK (juce::approximatelyEqual (state.tracks[0].crushBits, drumsynth::kMinCrushBits));
    CHECK (juce::approximatelyEqual (state.tracks[0].crushRate, drumsynth::kMaxCrushRateHz));
    CHECK (juce::approximatelyEqual (state.tracks[0].reverbSend, 1.0f));
    CHECK (juce::approximatelyEqual (state.tracks[0].delaySend, 0.0f));
    CHECK (juce::approximatelyEqual (state.tracks[0].swing, drumsynth::kMaxSwing));
    CHECK (juce::approximatelyEqual (state.tracks[1].swing, drumsynth::kStraightSwing));
    CHECK (juce::approximatelyEqual (state.effects.reverbSize, 1.0f));
    CHECK (state.effects.delayTime == drumsynth::SendFxSettings {}.delayTime);
    CHECK (juce::approximatelyEqual (state.effects.delayFeedback, drumsynth::kMaxDelayFeedback));

    scratch.deleteRecursively();
}

int main()
{
    testRoundTrip();
    testDefaultsAndRepairs();
    testErrors();
    testTwoBarPatterns();
    testNewSoundsAndEffects();
    testVersionOneFilesStillLoad();

    if (failures == 0)
        std::printf ("All project tests passed\n");

    return failures == 0 ? 0 : 1;
}
