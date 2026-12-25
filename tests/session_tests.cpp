// Tests for SynthSession: a drum synth that plays, saves and loads with no window.

#include "session/SynthSession.h"

#include <juce_events/juce_events.h>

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

constexpr double rate = 48000.0;

// Plays with the session's own clock, as the app does.
static float playedPeak (SynthSession& session, int numFrames)
{
    juce::AudioBuffer<float> out (2, 480);
    float peak = 0.0f;
    for (int done = 0; done < numFrames; done += 480)
    {
        std::array<drumsynth::StepEvent, 128> events;
        const int n = session.sequencer.advance (rate, 480, events.data(), (int) events.size());
        out.clear();
        session.engine.render (out.getArrayOfWritePointers(), 2, 480, events.data(), n);
        session.meterOutput (out.getArrayOfReadPointers(), 2, 480);
        peak = juce::jmax (peak, out.getMagnitude (0, 480));
    }
    return peak;
}

static void testPlaysWithoutAWindow()
{
    SynthSession session;
    session.engine.prepare (rate);
    session.setPattern (0, drumsynth::NoteValue::quarter, 4, 0xfu);
    CHECK (near (playedPeak (session, 4800), 0.0));

    session.setPlaying (true);
    const float peak = playedPeak (session, 24000);
    CHECK (peak > 0.1f);
    CHECK (near (session.takeOutputPeak(), peak));
    CHECK (near (session.takeOutputPeak(), 0.0));

    session.setPlaying (false);
    playedPeak (session, 4800);
    CHECK (near (playedPeak (session, 48000), 0.0));
}

static void testMuteAndSolo()
{
    SynthSession session;
    session.engine.prepare (rate);
    session.setPattern (0, drumsynth::NoteValue::quarter, 4, 0xfu);
    auto heard = [&session]
    {
        session.setPlaying (true);
        const bool result = playedPeak (session, 24000) > 0.01f;
        session.setPlaying (false);
        playedPeak (session, 4800);
        return result;
    };

    CHECK (heard());
    session.setMuted (0, true);
    CHECK (! heard());
    session.setMuted (0, false);
    session.setSoloed (1, true);
    CHECK (! heard() && session.isSilencedBySolo (0) && ! session.isSilencedBySolo (1));
    session.setSoloed (0, true);
    CHECK (heard());
}

static void fillIn (SynthSession& session)
{
    session.engine.setEngine (2, drumsynth::EngineType::fm);
    session.engine.setParam (2, 1, 3.0f);
    session.setPattern (2, drumsynth::NoteValue::eighth, 7, 0x55u);
    session.sequencer.setSwing (2, 62.0);
    session.setTrackName (2, "Bell");
    session.setMuted (1, true);
    session.setSoloed (2, true);
    session.engine.setVolumeDb (2, -7.0f);
    session.engine.setPan (2, 0.25f);
    session.engine.setFilter (2, drumsynth::FilterType::highPass, 400.0f, 0.3f);
    session.engine.setCrush (2, 8.0f, 9000.0f);
    session.engine.setSends (2, 0.4f, 0.6f);
    auto fx = session.engine.getSendFx();
    fx.reverbType = drumsynth::ReverbType::spring;
    fx.delayFeedback = 0.7f;
    session.engine.setSendFx (fx);
    session.setBpm (93.0);
}

static void checkFilledIn (const SynthSession& session)
{
    const auto lane = session.getLane (2);
    CHECK (session.engine.getEngine (2) == drumsynth::EngineType::fm && near (session.engine.getParam (2, 1), 3.0));
    CHECK (lane.noteValue == drumsynth::NoteValue::eighth && lane.numSteps == 7 && lane.stepMask == 0x55u && lane.name == "Bell");
    CHECK (near (session.sequencer.getSwing (2), 62.0));
    CHECK (session.isMuted (1) && ! session.isMuted (2) && session.isSoloed (2) && ! session.isSoloed (1));
    CHECK (near (session.engine.getVolumeDb (2), -7.0) && near (session.engine.getPan (2), 0.25));
    CHECK (session.engine.getFilterType (2) == drumsynth::FilterType::highPass);
    CHECK (near (session.engine.getFilterCutoff (2), 400.0) && near (session.engine.getFilterResonance (2), 0.3));
    CHECK (near (session.engine.getCrushBits (2), 8.0) && near (session.engine.getCrushRate (2), 9000.0));
    CHECK (near (session.engine.getReverbSend (2), 0.4) && near (session.engine.getDelaySend (2), 0.6));
    CHECK (session.engine.getSendFx().reverbType == drumsynth::ReverbType::spring);
    CHECK (near (session.engine.getSendFx().delayFeedback, 0.7));
    CHECK (near (session.getBpm(), 93.0));
}

static void testSaveAndOpen()
{
    const auto file = juce::File::createTempFile (".drumsynth");
    SynthSession session;
    fillIn (session);
    CHECK (session.hasContent());
    CHECK (project::save (session.capture(), file).isEmpty());

    ProjectState state;
    CHECK (project::load (file, state).isEmpty());
    file.deleteFile();

    SynthSession opened;
    opened.setProjectFile (file);
    const int before = opened.getGeneration();
    opened.apply (state);
    checkFilledIn (opened);
    CHECK (opened.getGeneration() != before);
    CHECK (opened.getProjectFile() == juce::File()); // or Save would write this over the old project

    // The exporter gets the same.
    const auto pattern = opened.capturePattern();
    const auto& t = pattern.tracks[2];
    CHECK (t.sound.engine == drumsynth::EngineType::fm && t.stepMask == 0x55u && t.numSteps == 7 && near (t.swing, 62.0));
    CHECK (t.name == "Bell" && pattern.tracks[0].name == "Track 1");
    CHECK (near (pattern.bpm, 93.0) && pattern.effects.reverbType == drumsynth::ReverbType::spring);
    CHECK (near (t.reverbSend, 0.4) && near (t.crushBits, 8.0) && near (t.volumeDb, -7.0) && t.soloed);
}

static void testReset()
{
    SynthSession session;
    CHECK (! session.hasContent());
    const auto fresh = juce::JSON::toString (project::toVar (session.capture()));
    fillIn (session);
    session.reset();
    CHECK (! session.hasContent());
    CHECK (juce::JSON::toString (project::toVar (session.capture())) == fresh);
}

static void testNamesAndLimits()
{
    SynthSession session;
    session.setTrackName (0, "  Boom\n");
    CHECK (session.getDisplayName (0) == "Boom");
    session.setTrackName (0, "Track 1"); // the default clears it
    CHECK (session.getLane (0).name.isEmpty() && session.getDisplayName (0) == "Track 1");

    session.setPattern (0, drumsynth::NoteValue::sixteenth, 4, 0xffffu);
    CHECK (session.getLane (0).stepMask == 0xfu);
    session.setBpm (5000.0);
    CHECK (near (session.getBpm(), drumsynth::kMaxBpm));
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    testPlaysWithoutAWindow();
    testMuteAndSolo();
    testSaveAndOpen();
    testReset();
    testNamesAndLimits();

    if (failures == 0)
        std::printf ("All session tests passed\n");

    return failures == 0 ? 0 : 1;
}
