// Minimal self-contained tests for the engine core (no test framework needed).

#include "DrumSynth.h"
#include "MidiMap.h"
#include "PatternBars.h"
#include "PatternLength.h"
#include "Mixer.h"
#include "Timing.h"
#include "SendFx.h"
#include "Sequencer.h"
#include "TrackFx.h"

#include <vector>

#include <algorithm>

#include <cmath>
#include <cstdio>

using namespace drumsynth;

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

static bool near (double a, double b, double eps = 1e-6) { return std::abs (a - b) < eps; }

static void testStepLengths()
{
    // 120 BPM: quarter = 0.5 s, eighth = 0.25 s, sixteenth = 0.125 s.
    CHECK (near (stepLengthSeconds (120.0, NoteValue::quarter), 0.5));
    CHECK (near (stepLengthSeconds (120.0, NoteValue::eighth), 0.25));
    CHECK (near (stepLengthSeconds (120.0, NoteValue::sixteenth), 0.125));

    // 48 kHz at 120 BPM: a sixteenth is 6000 samples.
    CHECK (near (stepLengthSamples (120.0, NoteValue::sixteenth, 48000.0), 6000.0));

    // 44.1 kHz at 90 BPM: an eighth is 14700 samples.
    CHECK (near (stepLengthSamples (90.0, NoteValue::eighth, 44100.0), 14700.0));
}

static void testLanesStayAligned()
{
    // At an awkward tempo, a bar of 16ths, 8ths and 4ths must all end on
    // exactly the same sample, so lanes never drift apart.
    const double bpm = 133.0, sr = 44100.0;
    const auto bar16 = stepStartSample (16, bpm, NoteValue::sixteenth, sr);
    const auto bar8 = stepStartSample (8, bpm, NoteValue::eighth, sr);
    const auto bar4 = stepStartSample (4, bpm, NoteValue::quarter, sr);
    CHECK (bar16 == bar8);
    CHECK (bar8 == bar4);

    // 100 bars later they still agree.
    CHECK (stepStartSample (1600, bpm, NoteValue::sixteenth, sr) == stepStartSample (400, bpm, NoteValue::quarter, sr));
}

static void testClamps()
{
    CHECK (stepsPerBar (NoteValue::eighth) == 8);
    CHECK (clampSteps (0) == 1);
    CHECK (clampSteps (64) == 32);
    CHECK (clampSteps (12) == 12);
    CHECK (near (clampBpm (5.0), 20.0));
    CHECK (near (clampBpm (999.0), 300.0));
}

static void testPatternCycle()
{
    CHECK (laneSixteenths (16, NoteValue::sixteenth) == 16);
    CHECK (laneSixteenths (3, NoteValue::quarter) == 12);
    CHECK (laneSixteenths (5, NoteValue::eighth) == 10);
    CHECK (laneSixteenths (0, NoteValue::eighth) == 2); // clamped to one step

    // 16 sixteenths against 3 quarters: back in line after 48 sixteenths (3 bars).
    std::vector<LaneLength> lanes { { 16, NoteValue::sixteenth, true }, { 3, NoteValue::quarter, true } };
    CHECK (patternCycle (lanes).sixteenths == 48);
    CHECK (! patternCycle (lanes).capped);

    // Lanes that do not count are ignored.
    lanes.push_back ({ 7, NoteValue::sixteenth, false });
    CHECK (patternCycle (lanes).sixteenths == 48);

    // A single short lane is its own cycle, even under a bar.
    CHECK (patternCycle (std::vector<LaneLength> { { 6, NoteValue::sixteenth, true } }).sixteenths == 6);

    // Nothing counts: one bar.
    CHECK (patternCycle (std::vector<LaneLength> {}).sixteenths == 16);
    CHECK (patternCycle (std::vector<LaneLength> { { 5, NoteValue::eighth, false } }).sixteenths == 16);

    // Coprime lengths run past the limit and are capped at 64 bars.
    std::vector<LaneLength> wild { { 31, NoteValue::sixteenth, true }, { 29, NoteValue::sixteenth, true },
                                   { 27, NoteValue::sixteenth, true } };
    CHECK (patternCycle (wild).sixteenths == kMaxExportSixteenths);
    CHECK (patternCycle (wild).capped);

    CHECK (clampExportBars (0) == 1);
    CHECK (clampExportBars (65) == 64);

    // 1 bar at 120 BPM is 2 s; frames line up with the sequencer grid.
    CHECK (sixteenthsToFrames (16, 120.0, 48000.0) == 96000);
    CHECK (sixteenthsToFrames (48, 133.0, 44100.0) == stepStartSample (12, 133.0, NoteValue::quarter, 44100.0));
}

static void testMidiMap()
{
    MidiMap map;
    CHECK (map.trackForNote (36, 1) == 0);
    CHECK (map.trackForNote (39, 10) == 3);
    CHECK (map.trackForNote (40, 1) == 4);
    CHECK (map.trackForNote (41, 1) == 5);
    CHECK (map.trackForNote (42, 1) == -1);
    CHECK (map.trackForNote (35, 1) == -1);

    map.channel = 10;
    CHECK (map.trackForNote (36, 1) == -1);
    CHECK (map.trackForNote (36, 10) == 0);
}


// Runs the sequencer for totalFrames in blocks of blockSize and returns the
// absolute frame of every event for one track.
static std::vector<int64_t> runSequencer (Sequencer& seq, int track, double sr, int64_t totalFrames, int blockSize)
{
    std::vector<int64_t> hits;
    StepEvent events[64];
    for (int64_t pos = 0; pos < totalFrames; pos += blockSize)
    {
        const int n = seq.advance (sr, blockSize, events, 64);
        for (int i = 0; i < n; ++i)
            if (events[i].track == track)
                hits.push_back (pos + events[i].offset);
    }
    return hits;
}

static void testSequencerTiming()
{
    // 120 BPM at 48 kHz: 16ths every 6000 frames. All 16 steps on.
    Sequencer seq;
    seq.setPattern (0, 0xFFFFu, 16, NoteValue::sixteenth);
    seq.setBpm (120.0);
    seq.setPlaying (true);

    auto hits = runSequencer (seq, 0, 48000.0, 48000, 500); // exactly one second
    CHECK (hits.size() == 8);
    for (size_t i = 0; i < hits.size(); ++i)
        CHECK (hits[i] == (int64_t) i * 6000);
}

static void testSequencerBlockSizeIndependent()
{
    // The same pattern gives the same hits whatever the block size, so a
    // step on a block boundary is neither doubled nor dropped.
    Sequencer s1, s2;
    for (auto* s : { &s1, &s2 })
    {
        s->setPattern (1, 0b1011u, 4, NoteValue::eighth);
        s->setBpm (133.0);
        s->setPlaying (true);
    }
    auto h1 = runSequencer (s1, 1, 44100.0, 44100 * 4, 64);
    auto h2 = runSequencer (s2, 1, 44100.0, 44100 * 4, 1000);
    CHECK (h1.size() == h2.size());
    for (size_t i = 0; i < h1.size() && i < h2.size(); ++i)
        CHECK (std::abs (h1[i] - h2[i]) <= 1);
}

static void testSequencerSwing()
{
    // 120 BPM at 48 kHz, 16ths (6000 frames) at 75% swing: the second step of
    // each pair moves half a step later, the first stays on the grid.
    Sequencer seq;
    seq.setPattern (0, 0xFFFFu, 16, NoteValue::sixteenth);
    seq.setSwing (0, 75.0);
    seq.setBpm (120.0);
    seq.setPlaying (true);

    auto hits = runSequencer (seq, 0, 48000.0, 48000, 500);
    CHECK (hits.size() == 8);
    for (size_t i = 0; i < hits.size(); ++i)
        CHECK (hits[i] == (int64_t) i * 6000 + (i % 2 == 1 ? 3000 : 0));

    // 50% is straight; values outside 50..75 are clamped.
    CHECK (near (clampSwing (40.0), 50.0));
    CHECK (near (clampSwing (90.0), 75.0));
    CHECK (near (swungStepBeat (3, 0.25, 50.0), 0.75));
    CHECK (near (swungStepBeat (3, 0.5, 66.0), 1.5 + 0.16));
    CHECK (near (swungStepBeat (2, 0.5, 66.0), 1.0));

    // Swing follows the lane's note value: an 8ths lane swings by eighths.
    Sequencer eighths;
    eighths.setPattern (2, 0xFFu, 8, NoteValue::eighth);
    eighths.setSwing (2, 60.0);
    eighths.setBpm (120.0);
    eighths.setPlaying (true);
    auto e = runSequencer (eighths, 2, 48000.0, 48000, 250);
    CHECK (e.size() == 4);
    if (e.size() == 4)
    {
        CHECK (e[0] == 0);
        CHECK (e[1] == 12000 + 2400); // 10% of a 24000-frame pair
        CHECK (e[2] == 24000);
        CHECK (e[3] == 36000 + 2400);
    }

    // Each lane swings on its own: a straight lane next to a swung one is unchanged.
    Sequencer two;
    two.setPattern (0, 0xFFFFu, 16, NoteValue::sixteenth);
    two.setPattern (1, 0xFFFFu, 16, NoteValue::sixteenth);
    two.setSwing (1, 70.0);
    two.setBpm (120.0);
    two.setPlaying (true);
    StepEvent events[64];
    std::vector<int64_t> a, b;
    for (int64_t pos = 0; pos < 48000; pos += 480)
    {
        const int n = two.advance (48000.0, 480, events, 64);
        for (int i = 0; i < n; ++i)
            (events[i].track == 0 ? a : b).push_back (pos + events[i].offset);
    }
    CHECK (a.size() == 8 && b.size() == 8);
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
    {
        CHECK (a[i] == (int64_t) i * 6000);
        CHECK (std::abs (b[i] - ((int64_t) i * 6000 + (i % 2 == 1 ? 2400 : 0))) <= 1);
    }

    // Block size does not matter with swing either, even when a swung step
    // falls in the block after its straight position.
    Sequencer s1, s2;
    for (auto* s : { &s1, &s2 })
    {
        s->setPattern (3, 0b1011u, 4, NoteValue::eighth);
        s->setSwing (3, 67.0);
        s->setBpm (133.0);
        s->setPlaying (true);
    }
    auto h1 = runSequencer (s1, 3, 44100.0, 44100 * 4, 64);
    auto h2 = runSequencer (s2, 3, 44100.0, 44100 * 4, 4096);
    CHECK (! h1.empty() && h1.size() == h2.size());
    for (size_t i = 0; i < h1.size() && i < h2.size(); ++i)
        CHECK (std::abs (h1[i] - h2[i]) <= 1);

    // The playhead moves to a swung step when it sounds, not before.
    CHECK (seq.stepAt (0, 0.25) == 0);   // straight position of step 1: still step 0
    CHECK (seq.stepAt (0, 0.375) == 1);  // swung step 1 starts at 0.375 beats
    CHECK (seq.stepAt (0, 0.5) == 2);
    CHECK (near (seq.getSwing (0), 75.0));
}

static void testSequencerPolymeter()
{
    // 4ths lane with 4 steps and 16ths lane with 16 steps line up on every bar.
    Sequencer seq;
    seq.setPattern (0, 0x1u, 4, NoteValue::quarter);      // step 1 only
    seq.setPattern (1, 0x1u, 16, NoteValue::sixteenth);   // step 1 only
    seq.setBpm (100.0);
    seq.setPlaying (true);

    StepEvent events[64];
    std::vector<int64_t> a, b;
    for (int64_t pos = 0; pos < 44100 * 10; pos += 256)
    {
        const int n = seq.advance (44100.0, 256, events, 64);
        for (int i = 0; i < n; ++i)
            (events[i].track == 0 ? a : b).push_back (pos + events[i].offset);
    }
    CHECK (! a.empty());
    CHECK (a == b);

    // Step lookup for the playheads.
    CHECK (seq.stepAt (0, 0.0) == 0);
    CHECK (seq.stepAt (0, 5.5) == 1);  // beat 5.5 -> 6th quarter -> step 1 of 4
    CHECK (seq.stepAt (1, 1.25) == 5);
}

static void testSequencerMuteAndStop()
{
    Sequencer seq;
    seq.setPattern (2, 0xFFFFFFFFu, 32, NoteValue::sixteenth);
    seq.setBpm (120.0);
    seq.setPlaying (true);
    seq.setMuted (2, true);
    CHECK (runSequencer (seq, 2, 48000.0, 48000, 512).empty());

    seq.setMuted (2, false);
    seq.setPlaying (false);
    CHECK (runSequencer (seq, 2, 48000.0, 48000, 512).empty());

    // Restarting resets to step 1 at frame 0.
    seq.setPlaying (true);
    auto hits = runSequencer (seq, 2, 48000.0, 6000, 500);
    CHECK (! hits.empty() && hits[0] == 0);
}

static void testVolumeAndPanLaws()
{
    CHECK (near (dbToGain (0.0f), 1.0, 1e-6));
    CHECK (near (dbToGain (-6.0f), 0.501187, 1e-5));
    CHECK (near (dbToGain (6.0f), 1.995262, 1e-5));
    CHECK (dbToGain (kMinVolumeDb) == 0.0f);   // bottom of the range is silence
    CHECK (dbToGain (-200.0f) == 0.0f);
    CHECK (near (dbToGain (99.0f), dbToGain (kMaxVolumeDb), 1e-6)); // clamped
    CHECK (near (clampVolumeDb (NAN), kDefaultVolumeDb));
    CHECK (near (clampPan (-5.0f), -1.0));
    CHECK (near (clampPan (NAN), 0.0));

    // Centre is unity on both sides, so old projects sound the same.
    auto c = panGains (0.0f);
    CHECK (near (c.left, 1.0, 1e-5) && near (c.right, 1.0, 1e-5));

    // Hard left / right silence the other side.
    auto l = panGains (-1.0f);
    CHECK (near (l.right, 0.0, 1e-5) && near (l.left, std::sqrt (2.0), 1e-5));
    auto r = panGains (1.0f);
    CHECK (near (r.left, 0.0, 1e-5) && near (r.right, std::sqrt (2.0), 1e-5));

    // Constant power across the whole sweep.
    for (int i = -10; i <= 10; ++i)
    {
        const auto g = panGains ((float) i / 10.0f);
        CHECK (near (g.left * g.left + g.right * g.right, 2.0, 1e-4));
    }

    const auto t = trackGains (-6.0f, 0.0f);
    CHECK (near (t.left, 0.501187, 1e-5) && near (t.right, 0.501187, 1e-5));
}

static void testGainRampIsSmooth()
{
    GainRamp ramp;
    ramp.prepare (48000.0, 0.01); // 480 frames
    CHECK (near (ramp.next().left, 1.0));

    ramp.setTarget ({ 0.0f, 2.0f });
    float prevL = 1.0f, prevR = 1.0f;
    float maxJump = 0.0f;
    for (int i = 0; i < 480; ++i)
    {
        const auto g = ramp.next();
        maxJump = std::max ({ maxJump, std::abs (g.left - prevL), std::abs (g.right - prevR) });
        prevL = g.left;
        prevR = g.right;
    }
    // No zipper: each frame moves by about 1/480 of the change.
    CHECK (maxJump < 0.003f);
    CHECK (! ramp.isRamping());
    CHECK (near (prevL, 0.0) && near (prevR, 2.0)); // lands exactly on target

    // Retargeting mid-ramp continues from where it is, without a jump.
    ramp.setTarget ({ 1.0f, 1.0f });
    for (int i = 0; i < 100; ++i)
        ramp.next();
    const auto mid = ramp.getCurrent();
    ramp.setTarget ({ 0.0f, 0.0f });
    const auto after = ramp.next();
    CHECK (std::abs (after.left - mid.left) < 0.01f);

    ramp.snap();
    CHECK (near (ramp.next().left, 0.0));
}

static void testFilterClamps()
{
    CHECK (near (clampCutoff (5.0f), kMinCutoffHz));
    CHECK (near (clampCutoff (1.0e6f), kMaxCutoffHz));
    CHECK (near (clampCutoff (NAN), kDefaultCutoffHz));
    CHECK (near (clampResonance (-1.0f), 0.0));
    CHECK (near (clampResonance (3.0f), 1.0));
    CHECK (toFilterType (2) == FilterType::highPass);
    CHECK (toFilterType (9) == FilterType::off);
    CHECK (toFilterType (-1) == FilterType::off);
    CHECK (near (resonanceToQ (0.0f), 0.70710678, 1e-6));
    CHECK (near (resonanceToQ (1.0f), 20.0, 1e-6));
}

// RMS of the filter's response to a sine, after letting it settle.
static double sineRms (FilterType type, float cutoff, float res, double freq, double sr = 48000.0)
{
    TrackFilter f;
    f.setParameters (type, cutoff, res);
    f.prepare (sr);

    const int settle = 4800, measure = 9600;
    double sum = 0.0;
    for (int i = 0; i < settle + measure; ++i)
    {
        float l = (float) std::sin (2.0 * 3.14159265358979 * freq * i / sr), r = l;
        f.process (l, r);
        if (i >= settle)
            sum += (double) l * l;
    }
    return std::sqrt (sum / measure) * std::sqrt (2.0); // 1.0 = unity gain
}

static void testFilterResponses()
{
    // Off passes the signal untouched.
    CHECK (near (sineRms (FilterType::off, 100.0f, 1.0f, 5000.0), 1.0, 1e-3));

    // Low-pass at 1 kHz: lows pass, highs are cut (12 dB/octave).
    CHECK (near (sineRms (FilterType::lowPass, 1000.0f, 0.0f, 100.0), 1.0, 0.02));
    CHECK (sineRms (FilterType::lowPass, 1000.0f, 0.0f, 8000.0) < 0.03);
    CHECK (near (sineRms (FilterType::lowPass, 1000.0f, 0.0f, 1000.0), 0.7071, 0.03)); // -3 dB at cutoff

    // High-pass at 1 kHz: the opposite.
    CHECK (sineRms (FilterType::highPass, 1000.0f, 0.0f, 100.0) < 0.03);
    CHECK (near (sineRms (FilterType::highPass, 1000.0f, 0.0f, 10000.0), 1.0, 0.02));

    // Band-pass: peaks at the cutoff, cuts both sides.
    const double peak = sineRms (FilterType::bandPass, 1000.0f, 0.5f, 1000.0);
    CHECK (near (peak, 1.0, 0.05));
    CHECK (sineRms (FilterType::bandPass, 1000.0f, 0.5f, 100.0) < 0.2 * peak);
    CHECK (sineRms (FilterType::bandPass, 1000.0f, 0.5f, 10000.0) < 0.2 * peak);

    // Resonance boosts the low-pass at its cutoff.
    CHECK (sineRms (FilterType::lowPass, 1000.0f, 0.8f, 1000.0) > 3.0);

    // Cutoff above Nyquist at a low device rate stays stable.
    const double high = sineRms (FilterType::lowPass, 20000.0f, 1.0f, 1000.0, 22050.0);
    CHECK (std::isfinite (high) && high < 2.0);
}

static void testFilterSmoothing()
{
    const double sr = 48000.0;
    TrackFilter f;
    f.setParameters (FilterType::lowPass, 200.0f, 0.0f);
    f.prepare (sr);
    CHECK (near (f.getCurrentCutoff(), 200.0, 1e-6));

    // Jump the cutoff target: the actual cutoff glides there, it does not jump.
    f.setParameters (FilterType::lowPass, 12800.0f, 0.0f);
    CHECK (f.isGliding());
    float maxStep = 0.0f, prev = 0.0f;
    for (int i = 0; i < 4800; ++i)
    {
        float l = (float) std::sin (2.0 * 3.14159265358979 * 440.0 * i / sr), r = l;
        f.process (l, r);
        if (i == 0)
            CHECK (f.getCurrentCutoff() < 400.0); // one frame in, still near the start
        if (i > 0)
            maxStep = std::max (maxStep, std::abs (l - prev));
        prev = l;
    }
    // A 440 Hz sine at 48 kHz moves at most ~0.058 per frame; no clicks on top.
    CHECK (maxStep < 0.08f);
    CHECK (near (std::log2 (f.getCurrentCutoff()), std::log2 (12800.0), 0.1));

    // snap() jumps straight to the target.
    f.setParameters (FilterType::lowPass, 500.0f, 0.0f);
    f.snap();
    CHECK (near (f.getCurrentCutoff(), 500.0, 1e-6));
    CHECK (! f.isGliding());
}

static void testFilterTypeCrossfade()
{
    // Switching Off -> High-pass on a DC signal fades out over ~20 ms instead
    // of dropping to zero in one frame.
    const double sr = 48000.0;
    TrackFilter f;
    f.prepare (sr);
    for (int i = 0; i < 100; ++i)
    {
        float l = 1.0f, r = 1.0f;
        f.process (l, r);
        CHECK (near (l, 1.0));
    }

    f.setParameters (FilterType::highPass, 1000.0f, 0.0f);
    float prev = 1.0f, maxStep = 0.0f, last = 1.0f;
    for (int i = 0; i < 4800; ++i)
    {
        float l = 1.0f, r = 1.0f;
        f.process (l, r);
        maxStep = std::max (maxStep, std::abs (l - prev));
        prev = last = l;
    }
    CHECK (maxStep < 0.05f);
    CHECK (std::abs (last) < 1.0e-3f);
    CHECK (f.getType() == FilterType::highPass);
}

static void testPatternBars()
{
    // Steps for 1 and 2 bars at each note value.
    CHECK (stepsForBars (1, NoteValue::sixteenth) == 16);
    CHECK (stepsForBars (2, NoteValue::sixteenth) == 32);
    CHECK (stepsForBars (1, NoteValue::eighth) == 8);
    CHECK (stepsForBars (2, NoteValue::eighth) == 16);
    CHECK (stepsForBars (1, NoteValue::quarter) == 4);
    CHECK (stepsForBars (2, NoteValue::quarter) == 8);
    CHECK (stepsForBars (0, NoteValue::eighth) == 8);   // clamped to 1 bar
    CHECK (stepsForBars (9, NoteValue::eighth) == 16);  // clamped to 2 bars

    // The bar count follows from the step count; anything else is custom.
    CHECK (barsForSteps (16, NoteValue::sixteenth) == 1);
    CHECK (barsForSteps (32, NoteValue::sixteenth) == 2);
    CHECK (barsForSteps (16, NoteValue::eighth) == 2);
    CHECK (barsForSteps (8, NoteValue::quarter) == 2);
    CHECK (barsForSteps (5, NoteValue::eighth) == kCustomBars);
    CHECK (barsForSteps (24, NoteValue::sixteenth) == kCustomBars);
    CHECK (barsForSteps (12, NoteValue::quarter) == kCustomBars);

    // 1 -> 2 bars copies bar 1 into bar 2.
    {
        const auto p = setLaneBars (16, 0x1111u, NoteValue::sixteenth, 2);
        CHECK (p.numSteps == 32);
        CHECK (p.stepMask == 0x11111111u);
    }
    {
        const auto p = setLaneBars (8, 0x81u, NoteValue::eighth, 2);
        CHECK (p.numSteps == 16);
        CHECK (p.stepMask == 0x8181u);
    }
    {
        const auto p = setLaneBars (4, 0x5u, NoteValue::quarter, 2);
        CHECK (p.numSteps == 8);
        CHECK (p.stepMask == 0x55u);
    }

    // 2 -> 1 bar keeps bar 1 and drops bar 2.
    {
        const auto p = setLaneBars (32, 0xf0000101u, NoteValue::sixteenth, 1);
        CHECK (p.numSteps == 16);
        CHECK (p.stepMask == 0x0101u);
    }
    {
        const auto p = setLaneBars (16, 0xff03u, NoteValue::eighth, 1);
        CHECK (p.numSteps == 8);
        CHECK (p.stepMask == 0x03u);
    }

    // Same length: nothing changes.
    {
        const auto p = setLaneBars (32, 0x80000001u, NoteValue::sixteenth, 2);
        CHECK (p.numSteps == 32);
        CHECK (p.stepMask == 0x80000001u);
    }

    // From a custom length: steps that fit stay, new ones start empty.
    {
        const auto p = setLaneBars (5, 0x1fu, NoteValue::eighth, 2);
        CHECK (p.numSteps == 16);
        CHECK (p.stepMask == 0x1fu);
    }
    {
        const auto p = setLaneBars (24, 0xffffffu, NoteValue::sixteenth, 1);
        CHECK (p.numSteps == 16);
        CHECK (p.stepMask == 0xffffu);
    }

    // Stray bits above the step count are ignored, not copied into bar 2.
    {
        const auto p = setLaneBars (16, 0xffff0001u, NoteValue::sixteenth, 2);
        CHECK (p.stepMask == 0x00010001u);
    }

    // A 2-bar lane plays bar 2 and then wraps back to bar 1.
    {
        Sequencer seq;
        const auto p = setLaneBars (16, 0x1u, NoteValue::sixteenth, 2);
        seq.setPattern (0, p.stepMask, p.numSteps, NoteValue::sixteenth);
        CHECK (seq.stepAt (0, 4.0) == 16);  // beat 4 = first step of bar 2
        CHECK (seq.stepAt (0, 8.0) == 0);   // beat 8 = back to bar 1

        // 120 BPM at 48 kHz: one bar = 2 s = 96000 frames. Over 4 bars the
        // kick on step 0 of each bar fires 4 times.
        seq.setBpm (120.0);
        seq.setPlaying (true);
        int hits = 0;
        StepEvent events[64];
        for (int block = 0; block < 4 * 96000 / 512; ++block)
        {
            const int n = seq.advance (48000.0, 512, events, 64);
            for (int i = 0; i < n; ++i)
                hits += events[i].track == 0 ? 1 : 0;
        }
        CHECK (hits == 4);
    }

    // A 2-bar lane doubles the export cycle.
    {
        const std::vector<LaneLength> lanes { { 32, NoteValue::sixteenth, true }, { 8, NoteValue::eighth, true } };
        CHECK (patternCycle (lanes).sixteenths == 32);
    }
}

static void testMuteAndSolo()
{
    // No solo anywhere: only mute matters.
    CHECK (isTrackAudible (false, false, false));
    CHECK (! isTrackAudible (true, false, false));
    // A solo somewhere: only soloed tracks are heard.
    CHECK (isTrackAudible (false, true, true));
    CHECK (! isTrackAudible (false, false, true));
    // Mute wins over solo.
    CHECK (! isTrackAudible (true, true, true));
}

// --- Drum synth engines ------------------------------------------------------

static float peakOf (const std::vector<float>& v)
{
    float peak = 0.0f;
    for (float x : v)
        peak = std::max (peak, std::abs (x));
    return peak;
}

static bool allFinite (const std::vector<float>& v)
{
    return std::all_of (v.begin(), v.end(), [] (float x) { return std::isfinite (x); });
}

static void testEngineSpecs()
{
    for (int e = 0; e < kNumEngines; ++e)
    {
        const auto type = static_cast<EngineType> (e);
        const auto& spec = engineSpec (type);
        CHECK (spec.type == type);
        CHECK (spec.numParams >= 1 && spec.numParams <= kMaxParams);
        CHECK (engineFromId (spec.id) == type);

        const auto defaults = defaultParams (type);
        for (int i = 0; i < spec.numParams; ++i)
        {
            const auto& p = spec.params[(size_t) i];
            CHECK (p.min < p.max);
            CHECK (p.def >= p.min && p.def <= p.max);
            CHECK (defaults[(size_t) i] == p.def);
            CHECK (paramIndex (type, p.id) == i);
            if (p.logScale)
                CHECK (p.min > 0.0f);
        }
        // Unused slots stay at zero.
        for (int i = spec.numParams; i < kMaxParams; ++i)
            CHECK (defaults[(size_t) i] == 0.0f);
    }

    CHECK (toEngineType (99) == EngineType::kick);
    CHECK (toEngineType (5) == EngineType::cowbell);
    CHECK (engineFromId ("nope", EngineType::clap) == EngineType::clap);
    CHECK (paramIndex (EngineType::kick, "nope") == -1);
}

static void testParamClamps()
{
    const int tune = paramIndex (EngineType::kick, "tune");
    CHECK (clampParam (EngineType::kick, tune, 1.0e6f) == 150.0f);
    CHECK (clampParam (EngineType::kick, tune, -5.0f) == 30.0f);
    CHECK (clampParam (EngineType::kick, tune, std::nanf ("")) == 50.0f);
    CHECK (clampParam (EngineType::kick, 99, 3.0f) == 0.0f);

    const int claps = paramIndex (EngineType::clap, "claps");
    CHECK (clampParam (EngineType::clap, claps, 2.4f) == 2.0f);
    CHECK (clampParam (EngineType::clap, claps, 2.6f) == 3.0f);
}

static void testDefaultKit()
{
    CHECK (defaultTrackSound (0).engine == EngineType::kick);
    CHECK (defaultTrackSound (1).engine == EngineType::snare);
    CHECK (defaultTrackSound (2).engine == EngineType::hat);
    CHECK (defaultTrackSound (3).engine == EngineType::hat);
    CHECK (defaultTrackSound (4).engine == EngineType::tom);
    CHECK (defaultTrackSound (5).engine == EngineType::clap);

    // Track 4 is an open hat: same engine as track 3, longer decay.
    const int decay = paramIndex (EngineType::hat, "decay");
    CHECK (defaultTrackSound (3).params[(size_t) decay] > defaultTrackSound (2).params[(size_t) decay] * 4.0f);
}

static void testEveryEngineSounds()
{
    // Defaults and both extremes of every knob: audible, finite, not too
    // loud, and the hit ends by itself.
    for (int e = 0; e < kNumEngines; ++e)
    {
        const auto type = static_cast<EngineType> (e);
        const auto& spec = engineSpec (type);

        ParamValues lo {}, hi {};
        for (int i = 0; i < spec.numParams; ++i)
        {
            lo[(size_t) i] = spec.params[(size_t) i].min;
            hi[(size_t) i] = spec.params[(size_t) i].max;
        }

        for (const auto& values : { defaultParams (type), lo, hi })
        {
            const auto hit = renderHit (type, values, 48000.0, 8.0);
            const float peak = peakOf (hit);
            if (! (allFinite (hit) && peak > 0.05f && peak < 1.5f && hit.size() < (size_t) (48000 * 5)))
                std::printf ("  %s: peak %.3f, %.2f s\n", spec.name, (double) peak, (double) hit.size() / 48000.0);
            CHECK (allFinite (hit));
            CHECK (peak > 0.05f);
            CHECK (peak < 1.5f);
            CHECK (hit.size() < (size_t) (48000 * 5));
        }
    }
}

static void testHitsAreRepeatable()
{
    for (int e = 0; e < kNumEngines; ++e)
    {
        const auto type = static_cast<EngineType> (e);
        CHECK (renderHit (type, defaultParams (type), 44100.0) == renderHit (type, defaultParams (type), 44100.0));
    }
}

static void testDecayLengthensHits()
{
    for (int e = 0; e < kNumEngines; ++e)
    {
        const auto type = static_cast<EngineType> (e);
        int index = paramIndex (type, "decay");
        if (index < 0)
            index = paramIndex (type, "noiseDecay"); // snare
        CHECK (index >= 0);

        auto shortHit = defaultParams (type), longHit = defaultParams (type);
        shortHit[(size_t) index] = engineSpec (type).params[(size_t) index].min;
        longHit[(size_t) index] = engineSpec (type).params[(size_t) index].max;
        CHECK (renderHit (type, longHit, 48000.0, 8.0).size() > 3 * renderHit (type, shortHit, 48000.0, 8.0).size());
    }
}

// Frequency from upward zero crossings in [from, to).
static double measuredHz (const std::vector<float>& v, size_t from, size_t to, double sampleRate)
{
    int crossings = 0;
    size_t first = 0, last = 0;
    for (size_t i = from + 1; i < to && i < v.size(); ++i)
        if (v[i - 1] < 0.0f && v[i] >= 0.0f)
        {
            if (crossings == 0)
                first = i;
            last = i;
            ++crossings;
        }
    return crossings > 1 ? (double) (crossings - 1) * sampleRate / (double) (last - first) : 0.0;
}

static void testKickAndTomSettleOnTune()
{
    for (auto type : { EngineType::kick, EngineType::tom })
    {
        auto params = defaultParams (type);
        params[(size_t) paramIndex (type, "tune")] = 80.0f;
        params[(size_t) paramIndex (type, "decay")] = 2.0f;
        params[(size_t) paramIndex (type, "sweep")] = 24.0f;
        params[(size_t) paramIndex (type, "sweepTime")] = 10.0f;
        params[(size_t) paramIndex (type, "drive")] = 0.0f;
        if (type == EngineType::kick)
            params[(size_t) paramIndex (type, "click")] = 0.0f;
        else
            params[(size_t) paramIndex (type, "noise")] = 0.0f;

        const auto hit = renderHit (type, params, 48000.0);
        const double hz = measuredHz (hit, 24000, 48000, 48000.0);
        CHECK (near (hz, 80.0, 1.5));

        // It starts higher, by the sweep.
        CHECK (measuredHz (hit, 0, 1440, 48000.0) > hz * 1.2);
    }
}

static void testVelocityScalesLevel()
{
    CHECK (near (velocityGain (1.0f), 1.0));
    CHECK (near (velocityGain (0.0f), 0.0));
    CHECK (velocityGain (0.25f) > 0.1f);

    for (int e = 0; e < kNumEngines; ++e)
    {
        const auto type = static_cast<EngineType> (e);
        const auto loud = renderHit (type, defaultParams (type), 48000.0, 3.0, 1.0f);
        const auto soft = renderHit (type, defaultParams (type), 48000.0, 3.0, 0.5f);
        CHECK (near (peakOf (soft), peakOf (loud) * velocityGain (0.5f), 1e-4));
    }
}

static void testVoiceStopFades()
{
    DrumVoice v;
    v.prepare (48000.0);
    v.trigger (EngineType::kick, defaultParams (EngineType::kick), 1.0f);
    for (int i = 0; i < 2000; ++i)
        v.next();
    CHECK (v.isActive());

    v.stop();
    float previous = std::abs (v.next());
    int frames = 1;
    while (v.isActive() && frames < 1000)
    {
        const float now = std::abs (v.next());
        CHECK (now <= previous + 0.05f); // fading, no jumps
        previous = now;
        ++frames;
    }
    CHECK (! v.isActive());
    CHECK (frames <= DrumVoice::kFadeFrames + 2);
}

static void testTrackRetriggerDoesNotClick()
{
    DrumTrack track;
    track.prepare (48000.0);
    track.trigger (EngineType::kick, defaultParams (EngineType::kick), 1.0f);

    std::vector<float> l (4000, 0.0f), r (4000, 0.0f);
    float* out[2] { l.data(), r.data() };
    track.render (out, 2, 2000);
    CHECK (track.getFramesPlayed() == 2000);

    // Retrigger in the middle of the hit: the old one fades out under the new one.
    auto params = defaultParams (EngineType::kick);
    params[(size_t) paramIndex (EngineType::kick, "click")] = 0.0f;
    track.trigger (EngineType::kick, params, 1.0f);
    float* rest[2] { l.data() + 2000, r.data() + 2000 };
    track.render (rest, 2, 2000);
    CHECK (track.getFramesPlayed() == 2000);

    float biggestJump = 0.0f;
    for (size_t i = 1990; i < 2200; ++i)
        biggestJump = std::max (biggestJump, std::abs (l[i] - l[i - 1]));
    CHECK (biggestJump < 0.15f);

    track.kill();
    CHECK (! track.isActive());
    CHECK (track.getFramesPlayed() == -1);
}

static void testTrackAppliesMixAndFilter()
{
    const auto params = defaultParams (EngineType::snare);
    const auto mono = renderHit (EngineType::snare, params, 48000.0);

    GainRamp mix;
    mix.prepare (48000.0);
    mix.setTarget (trackGains (-6.0f, -1.0f)); // -6 dB, hard left
    mix.snap();

    DrumTrack track;
    track.prepare (48000.0);
    track.trigger (EngineType::snare, params, 1.0f);
    std::vector<float> l (256, 0.0f), r (256, 0.0f);
    float* out[2] { l.data(), r.data() };
    track.render (out, 2, 256, &mix);

    const double g = 0.501187 * std::sqrt (2.0);
    CHECK (near (l[100], mono[100] * g, 1e-4));
    CHECK (near (r[100], 0.0));

    // A low-pass at 100 Hz takes most of the snare's wires away.
    auto energy = [] (const std::vector<float>& v) { double e = 0.0; for (float x : v) e += (double) x * x; return e; };
    TrackFilter filter;
    filter.setParameters (FilterType::lowPass, 100.0f, 0.0f);
    filter.prepare (48000.0);
    DrumTrack filtered;
    filtered.prepare (48000.0);
    filtered.trigger (EngineType::snare, params, 1.0f);
    std::vector<float> fl (mono.size(), 0.0f), fr (mono.size(), 0.0f);
    float* fout[2] { fl.data(), fr.data() };
    filtered.render (fout, 2, (int) mono.size(), nullptr, &filter);
    CHECK (energy (fl) < energy (mono) * 0.25);
}

static void testNewEngines()
{
    constexpr double sr = 48000.0;

    // 808 sub: settles on its pitch and rings far longer than the kick.
    {
        auto params = defaultParams (EngineType::sub);
        params[(size_t) paramIndex (EngineType::sub, "tune")] = 50.0f;
        params[(size_t) paramIndex (EngineType::sub, "drive")] = 0.0f;
        params[(size_t) paramIndex (EngineType::sub, "sweep")] = 12.0f;
        params[(size_t) paramIndex (EngineType::sub, "sweepTime")] = 100.0f;
        const auto hit = renderHit (EngineType::sub, params, sr);
        CHECK (near (measuredHz (hit, 24000, 48000, sr), 50.0, 1.0));
        CHECK (measuredHz (hit, 0, 4800, sr) > 60.0); // starts above, by the sweep
        CHECK (hit.size() > 2 * renderHit (EngineType::kick, defaultParams (EngineType::kick), sr).size());
    }

    // Clave: a short ring at its pitch.
    {
        auto params = defaultParams (EngineType::clave);
        params[(size_t) paramIndex (EngineType::clave, "tune")] = 2000.0f;
        params[(size_t) paramIndex (EngineType::clave, "click")] = 0.0f;
        params[(size_t) paramIndex (EngineType::clave, "decay")] = 0.3f;
        const auto hit = renderHit (EngineType::clave, params, sr);
        CHECK (near (measuredHz (hit, 0, 4800, sr), 2000.0, 20.0));
        CHECK (hit.size() < (size_t) (sr * 0.5));
    }

    // FM with no modulation is a plain sine at Tune; with modulation it is
    // brighter (more zero crossings early on).
    {
        auto plain = defaultParams (EngineType::fm);
        plain[(size_t) paramIndex (EngineType::fm, "tune")] = 300.0f;
        plain[(size_t) paramIndex (EngineType::fm, "amount")] = 0.0f;
        const auto pure = renderHit (EngineType::fm, plain, sr);
        CHECK (near (measuredHz (pure, 0, 9600, sr), 300.0, 2.0));

        auto bright = plain;
        bright[(size_t) paramIndex (EngineType::fm, "amount")] = 1.0f;
        bright[(size_t) paramIndex (EngineType::fm, "ratio")] = 3.5f;
        bright[(size_t) paramIndex (EngineType::fm, "fmDecay")] = 1.0f;
        CHECK (measuredHz (renderHit (EngineType::fm, bright, sr), 0, 2400, sr) > 450.0);
    }

    // Shaker: a longer attack puts the loudest point later.
    {
        auto loudestAt = [] (const std::vector<float>& v)
        {
            return (size_t) std::distance (v.begin(), std::max_element (v.begin(), v.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); }));
        };
        auto quick = defaultParams (EngineType::shaker), slow = quick;
        quick[(size_t) paramIndex (EngineType::shaker, "attack")] = 1.0f;
        slow[(size_t) paramIndex (EngineType::shaker, "attack")] = 80.0f;
        CHECK (loudestAt (renderHit (EngineType::shaker, quick, sr)) < (size_t) (sr * 0.03));
        CHECK (loudestAt (renderHit (EngineType::shaker, slow, sr)) > (size_t) (sr * 0.04));
    }

    // Rimshot: short by default.
    CHECK (renderHit (EngineType::rimshot, defaultParams (EngineType::rimshot), sr).size() < (size_t) (sr * 0.15));

    // Engine numbers are stable (projects store ids, but keep them anyway).
    CHECK (toEngineType (6) == EngineType::rimshot);
    CHECK (toEngineType (10) == EngineType::sub);
    CHECK (engineFromId ("fm") == EngineType::fm);
}

static void testBitcrusher()
{
    CHECK (clampCrushBits (40.0f) == kMaxCrushBits);
    CHECK (clampCrushBits (std::nanf ("")) == kMaxCrushBits);
    CHECK (clampCrushRate (1.0f) == kMinCrushRateHz);
    CHECK (! crushBitsOn (16.0f) && crushBitsOn (8.0f));
    CHECK (! crushRateOn (kMaxCrushRateHz) && crushRateOn (8000.0f));

    // Off: the sound passes through untouched.
    Bitcrusher off;
    off.prepare (48000.0);
    off.setParameters (kMaxCrushBits, kMaxCrushRateHz);
    CHECK (! off.isOn());
    for (int i = 0; i < 100; ++i)
    {
        const float x = std::sin ((float) i * 0.1f) * 0.8f;
        CHECK (off.process (x) == x);
    }

    // 2 bits: only a few levels are left.
    Bitcrusher bits;
    bits.prepare (48000.0);
    bits.setParameters (2.0f, kMaxCrushRateHz);
    CHECK (bits.isOn());
    std::vector<float> levels;
    for (int i = 0; i < 1000; ++i)
    {
        const float y = bits.process (std::sin ((float) i * 0.01f) * 0.99f);
        if (std::find (levels.begin(), levels.end(), y) == levels.end())
            levels.push_back (y);
    }
    CHECK (levels.size() <= 5);

    // 1 kHz at 48 kHz: each value is held for 48 frames.
    Bitcrusher rate;
    rate.prepare (48000.0);
    rate.setParameters (kMaxCrushBits, 1000.0f);
    int changes = 0;
    float last = rate.process (0.0f);
    for (int i = 1; i < 4800; ++i)
    {
        const float y = rate.process ((float) i / 4800.0f);
        if (std::abs (y - last) > 0.0f)
            ++changes;
        last = y;
    }
    CHECK (changes >= 99 && changes <= 101);

    // A track's crusher changes what it plays.
    DrumTrack plain, crushed;
    plain.prepare (48000.0);
    crushed.prepare (48000.0);
    Bitcrusher crusher;
    crusher.prepare (48000.0);
    crusher.setParameters (3.0f, 4000.0f);
    plain.trigger (EngineType::snare, defaultParams (EngineType::snare), 1.0f);
    crushed.trigger (EngineType::snare, defaultParams (EngineType::snare), 1.0f);
    std::vector<float> pl (2000, 0.0f), pr (2000, 0.0f), cl (2000, 0.0f), cr (2000, 0.0f);
    float* pout[2] { pl.data(), pr.data() };
    float* cout[2] { cl.data(), cr.data() };
    plain.render (pout, 2, 2000);
    crushed.render (cout, 2, 2000, nullptr, nullptr, &crusher);
    CHECK (pl != cl);
    CHECK (allFinite (cl));
}

static void testDelaySync()
{
    CHECK (near (delaySeconds (DelaySync::d8, 120.0), 0.25));
    CHECK (near (delaySeconds (DelaySync::d8d, 120.0), 0.375));
    CHECK (near (delaySeconds (DelaySync::d16t, 120.0), 0.125 * 2.0 / 3.0));
    CHECK (near (delaySeconds (DelaySync::d4, 60.0), 1.0));
    CHECK (near (delaySeconds (DelaySync::d2, 20.0), kMaxDelaySeconds)); // capped
    CHECK (near (delaySeconds (DelaySync::d4, std::nan ("")), 0.5));     // bad tempo: 120

    for (int i = 0; i < kNumDelaySyncs; ++i)
    {
        const auto sync = static_cast<DelaySync> (i);
        CHECK (delaySyncFromId (delaySyncSpec (sync).id) == sync);
        if (i > 0)
            CHECK (delaySyncSpec (sync).quarters > delaySyncSpec (static_cast<DelaySync> (i - 1)).quarters);
    }
    CHECK (delaySyncFromId ("nope", DelaySync::d4) == DelaySync::d4);
    CHECK (toDelaySync (99) == DelaySync::d8d);

    SendFxSettings wild;
    wild.reverbSize = 3.0f;
    wild.delayFeedback = 1.0f;
    wild.delayLevel = std::nanf ("");
    wild.delayTime = static_cast<DelaySync> (42);
    const auto clamped = clampSendFx (wild);
    CHECK (clamped.reverbSize == 1.0f);
    CHECK (clamped.delayFeedback == kMaxDelayFeedback);
    CHECK (clamped.delayLevel == SendFxSettings {}.delayLevel);
    CHECK (clamped.delayTime == DelaySync::d8d);
    CHECK (clampSend (-1.0f) == 0.0f && clampSend (2.0f) == 1.0f);
}

static void testDelayEchoes()
{
    constexpr double sr = 48000.0;
    StereoDelay delay;
    delay.prepare (sr);
    delay.setParameters (0.25, 0.5f, 1.0f); // bright repeats, so the echoes keep their shape
    delay.snap();
    CHECK (near (delay.getDelayFrames(), 12000.0, 0.5));
    CHECK (! delay.isActive());

    const int n = 48000;
    std::vector<float> l ((size_t) n, 0.0f), r ((size_t) n, 0.0f);
    l[0] = 1.0f;
    r[0] = 1.0f;
    delay.process (l.data(), r.data(), n);
    CHECK (allFinite (l));

    // The input itself is not passed through (the bus is wet only).
    CHECK (std::abs (l[0]) < 1.0e-6f);

    auto peakNear = [&l] (int at)
    {
        float peak = 0.0f;
        for (int i = at - 20; i < at + 20; ++i)
            peak = std::max (peak, std::abs (l[(size_t) i]));
        return peak;
    };
    const float first = peakNear (12000), second = peakNear (24000), third = peakNear (36000);
    CHECK (first > 0.3f);
    CHECK (second < first && second > first * 0.3f);
    CHECK (third < second);
    // Nothing between the echoes.
    CHECK (peakNear (6000) < 1.0e-4f && peakNear (18000) < 1.0e-4f);

    // Left alone, the echoes die away and the delay goes idle.
    std::vector<float> quietL (4800, 0.0f), quietR (4800, 0.0f);
    int blocks = 0;
    while (delay.isActive() && blocks < 200)
    {
        std::fill (quietL.begin(), quietL.end(), 0.0f);
        std::fill (quietR.begin(), quietR.end(), 0.0f);
        delay.process (quietL.data(), quietR.data(), 4800);
        ++blocks;
    }
    CHECK (! delay.isActive());

    // A new time glides rather than jumps.
    delay.setParameters (0.5, 0.5f, 1.0f);
    std::fill (quietL.begin(), quietL.end(), 0.0f);
    quietL[0] = 1.0f;
    delay.process (quietL.data(), quietR.data(), 480);
    CHECK (delay.getDelayFrames() > 12000.0 && delay.getDelayFrames() < 24000.0);
}

static void testReverbTail()
{
    constexpr double sr = 48000.0;
    auto tailLength = [sr] (float size)
    {
        Reverb reverb;
        reverb.prepare (sr);
        reverb.setParameters (size, 0.5f);

        std::vector<float> l (480, 0.0f), r (480, 0.0f);
        l[0] = r[0] = 1.0f;
        int frames = 0;
        float peak = 0.0f;
        bool finite = true;
        while ((frames == 0 || reverb.isActive()) && frames < (int) (sr * 30.0))
        {
            reverb.process (l.data(), r.data(), 480);
            for (size_t i = 0; i < l.size(); ++i)
            {
                peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
                finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
            }
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            frames += 480;
        }
        CHECK (finite);
        CHECK (peak > 1.0e-3f && peak < 1.0f);
        return frames;
    };

    const int small = tailLength (0.0f), big = tailLength (1.0f);
    CHECK (small > (int) (sr * 0.2));
    CHECK (big > 2 * small);
    CHECK (big < (int) (sr * 30.0)); // it does end

    // Stereo: the two sides differ.
    Reverb reverb;
    reverb.prepare (sr);
    reverb.setParameters (0.6f, 0.6f);
    std::vector<float> l (9600, 0.0f), r (9600, 0.0f);
    l[0] = r[0] = 1.0f;
    reverb.process (l.data(), r.data(), 9600);
    CHECK (l != r);
}

static void testReverbTypes()
{
    constexpr double sr = 48000.0;
    CHECK (toReverbType (99) == ReverbType::hall);
    CHECK (reverbTypeFromId ("nope") == ReverbType::hall);
    CHECK (SendFxSettings {}.reverbType == ReverbType::hall);
    SendFxSettings wild;
    wild.reverbType = static_cast<ReverbType> (-3);
    CHECK (clampSendFx (wild).reverbType == ReverbType::hall);

    // An impulse through each type: finite, about the same loudness, and it ends.
    // Returns the tail length in frames; fills energy in the first 0.3 s.
    auto run = [sr] (ReverbType type, float size, double& earlyRms)
    {
        Reverb reverb;
        reverb.prepare (sr);
        reverb.setParameters (type, size, 0.6f);
        CHECK (reverb.getType() == type);

        std::vector<float> l (480, 0.0f), r (480, 0.0f);
        l[0] = r[0] = 1.0f;
        int frames = 0;
        double energy = 0.0;
        bool finite = true;
        while ((frames == 0 || reverb.isActive()) && frames < (int) (sr * 30.0))
        {
            reverb.process (l.data(), r.data(), 480);
            for (size_t i = 0; i < l.size(); ++i)
            {
                finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
                if (frames < (int) (sr * 0.3))
                    energy += (double) l[i] * l[i] + (double) r[i] * r[i];
            }
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            frames += 480;
        }
        CHECK (finite);
        earlyRms = std::sqrt (energy / (sr * 0.6));
        return frames;
    };

    double hallRms = 0.0;
    const int hall = run (ReverbType::hall, 0.6f, hallRms);
    for (int t = 0; t < kNumReverbTypes; ++t)
    {
        double rms = 0.0;
        const int len = run (static_cast<ReverbType> (t), 0.6f, rms);
        if (! (rms > hallRms * 0.35 && rms < hallRms * 2.8))
            std::printf ("  %s: rms %.5f against hall %.5f\n", reverbTypeSpec (static_cast<ReverbType> (t)).name, rms, hallRms);
        CHECK (rms > hallRms * 0.35 && rms < hallRms * 2.8);
        CHECK (len < (int) (sr * 30.0));
    }

    double unused = 0.0;
    // Room is shorter than Hall.
    CHECK (run (ReverbType::room, 0.6f, unused) < hall / 2);

    // Gated: the tail stops soon after the hold time, which Size sets.
    const int gateShort = run (ReverbType::gated, 0.0f, unused);
    const int gateLong = run (ReverbType::gated, 1.0f, unused);
    CHECK (gateShort < (int) (sr * (kMinGateSeconds + 0.15)));
    CHECK (gateLong > (int) (sr * kMaxGateSeconds));
    CHECK (gateLong < (int) (sr * (kMaxGateSeconds + 0.15)));

    // Changing type while a tail rings fades it out rather than jumping.
    Reverb reverb;
    reverb.prepare (sr);
    reverb.setParameters (ReverbType::hall, 0.8f, 0.6f);
    std::vector<float> l (4800, 0.0f), r (4800, 0.0f);
    l[0] = r[0] = 1.0f;
    reverb.process (l.data(), r.data(), 4800);
    std::fill (l.begin(), l.end(), 0.0f);
    std::fill (r.begin(), r.end(), 0.0f);
    reverb.setParameters (ReverbType::plate, 0.8f, 0.6f);
    reverb.process (l.data(), r.data(), 4800);
    float biggestJump = 0.0f;
    for (size_t i = 1; i < l.size(); ++i)
        biggestJump = std::max (biggestJump, std::abs (l[i] - l[i - 1]));
    CHECK (biggestJump < 0.05f);
    CHECK (reverb.getType() == ReverbType::plate);
}

static void testTrackSends()
{
    const auto params = defaultParams (EngineType::snare);

    GainRamp mix, send;
    mix.prepare (48000.0);
    send.prepare (48000.0);
    mix.setTarget (trackGains (0.0f, 0.0f));
    send.setTarget ({ 0.5f, 0.5f });
    mix.snap();
    send.snap();

    DrumTrack track;
    track.prepare (48000.0);
    track.trigger (EngineType::snare, params, 1.0f);
    std::vector<float> l (512, 0.0f), r (512, 0.0f), busL (512, 0.0f), busR (512, 0.0f);
    float* out[2] { l.data(), r.data() };
    SendTarget target;
    target.gain = &send;
    target.bus[0] = busL.data();
    target.bus[1] = busR.data();
    track.render (out, 2, 512, &mix, nullptr, nullptr, &target, 1);

    for (size_t i = 0; i < 512; i += 37)
    {
        CHECK (near (busL[i], l[i] * 0.5f, 1e-6));
        CHECK (near (busR[i], r[i] * 0.5f, 1e-6));
    }
    CHECK (peakOf (busL) > 0.05f);
}

// --- Following a host's transport ------------------------------------------

// A hit, as a frame count since the run started.
struct HostRun
{
    std::vector<int64_t> hits;
    int64_t frames = 0;

    void block (Sequencer& seq, const HostPosition& host, double sr, int numFrames, int track = 0)
    {
        StepEvent events[64];
        const int n = seq.advanceWithHost (host, sr, numFrames, events, 64);
        for (int i = 0; i < n; ++i)
        {
            CHECK (events[i].offset >= 0 && events[i].offset < numFrames);
            CHECK (i == 0 || events[i].offset >= events[i - 1].offset);
            if (events[i].track == track)
                hits.push_back (frames + events[i].offset);
        }
        frames += numFrames;
    }
};

static HostPosition hostAt (double beat, double bpm = 120.0)
{
    HostPosition host;
    host.beat = beat;
    host.bpm = bpm;
    host.playing = true;
    return host;
}

static void testHostMatchesOwnClock()
{
    // From beat 0, following a host gives the same frames as the own clock.
    for (const int blockSize : { 32, 441, 512, 1000 })
    {
        Sequencer own, following;
        for (auto* s : { &own, &following })
            s->setPattern (0, 0x5a35u, 15, NoteValue::sixteenth);
        own.setBpm (97.0);
        own.setPlaying (true);

        const int64_t total = 44100 * 20;
        const auto expected = runSequencer (own, 0, 44100.0, total / blockSize * blockSize, blockSize);

        HostRun run;
        for (int64_t f = 0; f + blockSize <= total; f += blockSize)
            run.block (following, hostAt ((double) f * 97.0 / 60.0 / 44100.0, 97.0), 44100.0, blockSize);

        CHECK (run.hits.size() == expected.size());
        for (size_t i = 0; i < std::min (run.hits.size(), expected.size()); ++i)
            CHECK (std::abs (run.hits[i] - expected[i]) <= 1);
    }
}

static void testHostStartsAnywhere()
{
    // Steps belong to the song position: at 120 BPM and 48 kHz a beat is 24000 frames.
    Sequencer seq;
    seq.setPattern (0, 0b0010u, 4, NoteValue::quarter); // beats 1, 5, 9...

    HostRun mid;
    for (int i = 0; i < 100; ++i)
        mid.block (seq, hostAt (4.5 + i * 480 / 24000.0), 48000.0, 480);
    CHECK (mid.hits.size() == 1 && mid.hits[0] == 12000);
    CHECK (seq.isPlaying());
    CHECK (seq.stepAt (0, seq.getBeatPosition()) == 2); // beat 6.5

    // Starting a rounding error past a step still plays it, once.
    for (const double error : { -1.0e-9, 0.0, 1.0e-9 })
    {
        Sequencer s;
        s.setPattern (0, 0b0010u, 4, NoteValue::quarter);
        HostRun run;
        for (int i = 0; i < 10; ++i)
            run.block (s, hostAt (5.0 + error + i * 480 / 24000.0), 48000.0, 480);
        CHECK (run.hits.size() == 1 && run.hits[0] == 0);
    }

    // Jumping somewhere else plays from there.
    HostRun jump;
    jump.block (seq, hostAt (2.0), 48000.0, 480);
    jump.block (seq, hostAt (9.0), 48000.0, 480);
    jump.block (seq, hostAt (1.0), 48000.0, 480);
    CHECK (jump.hits.size() == 2 && jump.hits[0] == 480 && jump.hits[1] == 960);
}

static void testHostStoppedCountInAndPatternOff()
{
    Sequencer seq;
    seq.setPattern (0, 0xfu, 4, NoteValue::quarter);

    HostRun run;
    auto stopped = hostAt (0.0);
    stopped.playing = false;
    run.block (seq, stopped, 48000.0, 480);
    CHECK (run.hits.empty() && ! seq.isPlaying());

    // A count-in before the song is silent; beat 0 plays.
    HostRun countIn;
    for (int i = 0; i < 101; ++i)
        countIn.block (seq, hostAt (-2.0 + i * 480 / 24000.0), 48000.0, 480);
    CHECK (countIn.hits.size() == 1 && countIn.hits[0] == 48000);

    // Pattern off: the clock moves on, silently.
    seq.setPatternOn (false);
    HostRun off;
    off.block (seq, hostAt (8.0), 48000.0, 48000);
    CHECK (off.hits.empty() && seq.isPlaying());
    CHECK (near (seq.getBeatPosition(), 10.0));
}

static void testHostLoop()
{
    // A 1-beat loop (beats 4 to 5) with a hit on every beat and a block size
    // that does not divide it: exactly one hit each time round.
    constexpr int blockSize = 500, beatFrames = 24000;
    for (const bool tellsLoop : { true, false })
        for (const bool blockAligned : { true, false })
        {
            if (! tellsLoop && ! blockAligned)
                continue; // a mid-block wrap cannot be known without the loop points

            Sequencer seq;
            seq.setPattern (0, 0xffu, 8, NoteValue::quarter);
            HostRun run;
            int64_t songFrame = 0; // since beat 4
            for (int i = 0; i < 480; ++i)
            {
                int n = blockSize - (blockAligned ? 0 : 7);
                auto host = hostAt (4.0 + (double) songFrame / beatFrames);
                host.looping = tellsLoop;
                host.loopStart = 4.0;
                host.loopEnd = 5.0;
                run.block (seq, host, 48000.0, n);
                songFrame = (songFrame + n) % beatFrames;
            }
            CHECK (run.hits.size() == (size_t) ((run.frames - 1) / beatFrames + 1));
            for (size_t i = 0; i < run.hits.size(); ++i)
                CHECK (std::abs (run.hits[i] - (int64_t) i * beatFrames) <= 1);
        }

    // A host that only wraps between blocks reports the loop start next.
    // The step there has already played, so it must not play again.
    Sequencer seq;
    seq.setPattern (0, 0xffu, 8, NoteValue::quarter);
    HostRun run;
    auto host = hostAt (5.0 - 100.0 / beatFrames);
    host.looping = true;
    host.loopStart = 4.0;
    host.loopEnd = 5.0;
    run.block (seq, host, 48000.0, blockSize);
    host.beat = 4.0;
    run.block (seq, host, 48000.0, blockSize);
    CHECK (run.hits.size() == 1 && std::abs (run.hits[0] - 100) <= 1);
}

static void testHostTempoRamp()
{
    // The tempo changes on every block, so each block's end is only a guess
    // at where the next one starts. Every step still plays exactly once.
    for (const double direction : { 1.0, -1.0 })
    {
        Sequencer seq;
        seq.setPattern (0, 0xffffu, 16, NoteValue::sixteenth);
        HostRun run;
        double beat = 0.0, bpm = 140.0;
        for (int i = 0; i < 3000; ++i)
        {
            const double nextBpm = bpm + direction * 0.02;
            run.block (seq, hostAt (beat, bpm), 44100.0, 256);
            beat += 256.0 * 0.5 * (bpm + nextBpm) / 60.0 / 44100.0; // the true ramp
            bpm = nextBpm;
        }
        const auto expected = (int64_t) std::floor (beat / 0.25) + 1;
        CHECK (std::abs ((int64_t) run.hits.size() - expected) <= 1);
        for (size_t i = 1; i < run.hits.size(); ++i)
        {
            const auto gap = run.hits[i] - run.hits[i - 1];
            CHECK (gap > 2500 && gap < 9000);
        }
    }
}

static void testHostSwing()
{
    // Swung lanes keep the frames the own clock gives, at any block size.
    for (const int blockSize : { 64, 441, 1000 })
    {
        Sequencer own, following;
        for (auto* s : { &own, &following })
        {
            s->setPattern (0, 0xffffu, 16, NoteValue::sixteenth);
            s->setSwing (0, 66.0);
        }
        own.setBpm (97.0);
        own.setPlaying (true);

        const int64_t total = (int64_t) 44100 * 10 / blockSize * blockSize;
        const auto expected = runSequencer (own, 0, 44100.0, total, blockSize);
        HostRun run;
        for (int64_t f = 0; f < total; f += blockSize)
            run.block (following, hostAt ((double) f * 97.0 / 60.0 / 44100.0, 97.0), 44100.0, blockSize);

        CHECK (run.hits.size() == expected.size());
        for (size_t i = 0; i < std::min (run.hits.size(), expected.size()); ++i)
            CHECK (std::abs (run.hits[i] - expected[i]) <= 1);
    }

    // A 1-beat loop of swung 8ths, with a block size that does not divide it:
    // both steps play once each time round, the second at 75% of the beat.
    constexpr int blockSize = 490, beatFrames = 24000;
    Sequencer seq;
    seq.setPattern (0, 0xffu, 8, NoteValue::eighth);
    seq.setSwing (0, 75.0);
    HostRun run;
    int64_t songFrame = 0; // since beat 4
    for (int i = 0; i < 490; ++i)
    {
        auto host = hostAt (4.0 + (double) songFrame / beatFrames);
        host.looping = true;
        host.loopStart = 4.0;
        host.loopEnd = 5.0;
        run.block (seq, host, 48000.0, blockSize);
        songFrame = (songFrame + blockSize) % beatFrames;
    }
    CHECK (run.hits.size() == 21); // 240100 frames: ten times round, and the next first step
    for (size_t i = 0; i < run.hits.size(); ++i)
        CHECK (std::abs (run.hits[i] - ((int64_t) (i / 2) * beatFrames + (i % 2 == 0 ? 0 : 18000))) <= 1);
}

static void testInsertEvent()
{
    StepEvent events[3];
    int n = 0;
    n = insertEvent (events, n, 3, { 50, 0, 0 });
    n = insertEvent (events, n, 3, { 10, 1, -1, 0.5f });
    n = insertEvent (events, n, 3, { 10, 1, -1, 0.7f }); // same offset: keeps its order
    CHECK (n == 3);
    CHECK (near (events[0].velocity, 0.5) && near (events[1].velocity, 0.7) && events[2].offset == 50);
    CHECK (insertEvent (events, n, 3, {}) == 3); // full
}

int main()
{
    testStepLengths();
    testLanesStayAligned();
    testClamps();
    testMidiMap();
    testPatternCycle();
    testPatternBars();
    testSequencerTiming();
    testSequencerBlockSizeIndependent();
    testSequencerPolymeter();
    testSequencerSwing();
    testSequencerMuteAndStop();
    testVolumeAndPanLaws();
    testMuteAndSolo();
    testEngineSpecs();
    testParamClamps();
    testDefaultKit();
    testEveryEngineSounds();
    testHitsAreRepeatable();
    testDecayLengthensHits();
    testKickAndTomSettleOnTune();
    testVelocityScalesLevel();
    testVoiceStopFades();
    testTrackRetriggerDoesNotClick();
    testTrackAppliesMixAndFilter();
    testGainRampIsSmooth();
    testFilterClamps();
    testFilterResponses();
    testFilterSmoothing();
    testFilterTypeCrossfade();
    testNewEngines();
    testBitcrusher();
    testDelaySync();
    testDelayEchoes();
    testReverbTail();
    testReverbTypes();
    testTrackSends();
    testHostMatchesOwnClock();
    testHostStartsAnywhere();
    testHostStoppedCountInAndPatternOff();
    testHostLoop();
    testHostTempoRamp();
    testHostSwing();
    testInsertEvent();

    if (failures == 0)
        std::printf ("All core tests passed\n");

    return failures == 0 ? 0 : 1;
}
