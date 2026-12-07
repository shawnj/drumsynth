#include "SynthEngine.h"

#include <algorithm>

SynthEngine::SynthEngine()
{
    for (auto& v : pendingVelocity)
        v.store (1.0f);

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        setSound (i, drumsynth::defaultTrackSound (i));
}

drumsynth::TrackSound SynthEngine::getSound (int track) const
{
    const auto& t = tracks[(size_t) track];
    return { drumsynth::toEngineType (t.engine.load()), readParams (t) };
}

void SynthEngine::setSound (int track, const drumsynth::TrackSound& sound)
{
    if (track < 0 || track >= drumsynth::kNumTracks)
        return;

    auto& t = tracks[(size_t) track];
    const auto values = drumsynth::clampParams (sound.engine, sound.params);
    t.engine = (int) sound.engine;
    for (size_t i = 0; i < values.size(); ++i)
        t.params[i] = values[i];
}

void SynthEngine::setEngine (int track, drumsynth::EngineType type)
{
    setSound (track, { type, drumsynth::defaultParams (type) });
}

void SynthEngine::setParam (int track, int index, float value)
{
    if (track < 0 || track >= drumsynth::kNumTracks || index < 0 || index >= drumsynth::kMaxParams)
        return;

    tracks[(size_t) track].params[(size_t) index] = drumsynth::clampParam (getEngine (track), index, value);
}

void SynthEngine::setVolumeDb (int track, float db)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].volumeDb = drumsynth::clampVolumeDb (db);
}

void SynthEngine::setPan (int track, float pan)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].pan = drumsynth::clampPan (pan);
}

void SynthEngine::setFilter (int track, drumsynth::FilterType type, float cutoffHz, float resonance)
{
    if (track < 0 || track >= drumsynth::kNumTracks)
        return;

    auto& t = tracks[(size_t) track];
    t.filterType = (int) drumsynth::toFilterType ((int) type);
    t.filterCutoff = drumsynth::clampCutoff (cutoffHz);
    t.filterResonance = drumsynth::clampResonance (resonance);
}

void SynthEngine::trigger (int track, float velocity)
{
    if (track < 0 || track >= drumsynth::kNumTracks)
        return;

    pendingVelocity[(size_t) track].store (std::clamp (velocity, 0.0f, 1.0f));
    pendingTriggers.fetch_or (1u << (unsigned) track);
}

void SynthEngine::setSilenced (int track, bool silenced)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].silenced.store (silenced);
}

void SynthEngine::stopAll()
{
    pendingStopAll.store (1);
}

drumsynth::ParamValues SynthEngine::readParams (const Track& t) const noexcept
{
    drumsynth::ParamValues values {};
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = t.params[i].load();
    return values;
}

void SynthEngine::hit (Track& t, float velocity) noexcept
{
    t.voices.trigger (drumsynth::toEngineType (t.engine.load()), readParams (t), velocity);
}

void SynthEngine::prepare (double outputSampleRate)
{
    outputRate.store (outputSampleRate > 0 ? outputSampleRate : 44100.0);

    // Called before the audio callback starts, so touching the voices is safe.
    for (auto& t : tracks)
    {
        t.voices.prepare (outputRate.load());
        t.mix.setTarget (drumsynth::trackGains (t.volumeDb.load(), t.pan.load()));
        t.mix.prepare (outputRate.load());
        t.filter.setParameters ((drumsynth::FilterType) t.filterType.load(), t.filterCutoff.load(), t.filterResonance.load());
        t.filter.prepare (outputRate.load());
        t.framesPlayed.store (-1);
    }
}

void SynthEngine::render (float* const* outputs, int numOutputs, int numFrames,
                          const drumsynth::StepEvent* events, int numEvents)
{
    const auto triggers = pendingTriggers.exchange (0);
    const bool stopEverything = pendingStopAll.exchange (0) != 0;
    const int numOut = std::min (2, numOutputs);

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        auto& t = tracks[(size_t) i];

        t.mix.setTarget (drumsynth::trackGains (t.volumeDb.load(), t.pan.load()));
        t.filter.setParameters ((drumsynth::FilterType) t.filterType.load(), t.filterCutoff.load(), t.filterResonance.load());
        if (! t.voices.isActive())
        {
            // Nothing playing, so jump; ramps only matter while sounding.
            t.mix.snap();
            t.filter.snap();
            t.filter.reset();
        }

        // Muted or left out by solo just now: fade out what is still ringing.
        const bool silencedNow = t.silenced.load();
        if (stopEverything || (silencedNow && ! t.wasSilenced))
            t.voices.stop();
        t.wasSilenced = silencedNow;

        if ((triggers & (1u << (unsigned) i)) != 0)
            hit (t, pendingVelocity[(size_t) i].load());

        // Render in segments, with a new hit at each sequencer step for this track.
        int cursor = 0;
        auto renderUntil = [&] (int frame)
        {
            if (frame <= cursor)
                return;

            float* segment[2] {};
            for (int ch = 0; ch < numOut; ++ch)
                segment[ch] = outputs[ch] != nullptr ? outputs[ch] + cursor : nullptr;

            t.voices.render (segment, numOut, frame - cursor, &t.mix, &t.filter);
            cursor = frame;
        };

        for (int e = 0; e < numEvents; ++e)
        {
            if (events[e].track != i)
                continue;

            renderUntil (events[e].offset);
            hit (t, 1.0f);
        }

        renderUntil (numFrames);

        if (! t.voices.isActive())
        {
            t.mix.snap();
            t.filter.snap();
            t.filter.reset();
        }

        t.framesPlayed.store (t.voices.getFramesPlayed());
    }
}
