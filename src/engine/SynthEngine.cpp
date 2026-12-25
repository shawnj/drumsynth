#include "SynthEngine.h"

#include <algorithm>

SynthEngine::SynthEngine()
{
    for (auto& v : pendingVelocity)
        v.store (1.0f);

    for (auto* bus : { &reverbBus, &delayBus })
        for (auto& ch : *bus)
            ch.assign ((size_t) kChunkFrames, 0.0f);

    setSendFx ({});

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
    setFilterType (track, type);
    setFilterCutoff (track, cutoffHz);
    setFilterResonance (track, resonance);
}

void SynthEngine::setFilterType (int track, drumsynth::FilterType type)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].filterType = (int) drumsynth::toFilterType ((int) type);
}

void SynthEngine::setFilterCutoff (int track, float cutoffHz)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].filterCutoff = drumsynth::clampCutoff (cutoffHz);
}

void SynthEngine::setFilterResonance (int track, float resonance)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].filterResonance = drumsynth::clampResonance (resonance);
}

void SynthEngine::setCrush (int track, float bits, float rateHz)
{
    setCrushBits (track, bits);
    setCrushRate (track, rateHz);
}

void SynthEngine::setCrushBits (int track, float bits)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].crushBits = drumsynth::clampCrushBits (bits);
}

void SynthEngine::setCrushRate (int track, float rateHz)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].crushRate = drumsynth::clampCrushRate (rateHz);
}

void SynthEngine::setSends (int track, float reverbAmount, float delayAmount)
{
    setReverbSend (track, reverbAmount);
    setDelaySend (track, delayAmount);
}

void SynthEngine::setReverbSend (int track, float amount)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].reverbSend = drumsynth::clampSend (amount);
}

void SynthEngine::setDelaySend (int track, float amount)
{
    if (track >= 0 && track < drumsynth::kNumTracks)
        tracks[(size_t) track].delaySend = drumsynth::clampSend (amount);
}

drumsynth::SendFxSettings SynthEngine::getSendFx() const
{
    drumsynth::SendFxSettings s;
    s.reverbType = drumsynth::toReverbType (reverbType.load());
    s.reverbSize = reverbSize.load();
    s.reverbTone = reverbTone.load();
    s.reverbLevel = reverbLevel.load();
    s.delayTime = drumsynth::toDelaySync (delayTime.load());
    s.delayFeedback = delayFeedback.load();
    s.delayTone = delayTone.load();
    s.delayLevel = delayLevel.load();
    return s;
}

void SynthEngine::setSendFx (const drumsynth::SendFxSettings& settings)
{
    const auto s = drumsynth::clampSendFx (settings);
    reverbType = (int) s.reverbType;
    reverbSize = s.reverbSize;
    reverbTone = s.reverbTone;
    reverbLevel = s.reverbLevel;
    delayTime = (int) s.delayTime;
    delayFeedback = s.delayFeedback;
    delayTone = s.delayTone;
    delayLevel = s.delayLevel;
}

void SynthEngine::changeSendFx (const drumsynth::SendFxSettings& from, const drumsynth::SendFxSettings& to)
{
    const auto a = drumsynth::clampSendFx (from), b = drumsynth::clampSendFx (to);
    auto change = [] (auto& stored, auto before, auto after)
    {
        if (before < after || after < before)
            stored = after;
    };
    change (reverbType, (int) a.reverbType, (int) b.reverbType);
    change (reverbSize, a.reverbSize, b.reverbSize);
    change (reverbTone, a.reverbTone, b.reverbTone);
    change (reverbLevel, a.reverbLevel, b.reverbLevel);
    change (delayTime, (int) a.delayTime, (int) b.delayTime);
    change (delayFeedback, a.delayFeedback, b.delayFeedback);
    change (delayTone, a.delayTone, b.delayTone);
    change (delayLevel, a.delayLevel, b.delayLevel);
}

bool SynthEngine::isSounding() const
{
    for (const auto& t : tracks)
        if (t.framesPlayed.load() >= 0)
            return true;
    return effectsSounding.load();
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

void SynthEngine::updateTargets (Track& t) noexcept
{
    const auto gains = drumsynth::trackGains (t.volumeDb.load(), t.pan.load());
    auto scaled = [gains] (float amount) { return drumsynth::StereoGain { gains.left * amount, gains.right * amount }; };

    t.mix.setTarget (gains);
    t.reverbMix.setTarget (scaled (t.reverbSend.load()));
    t.delayMix.setTarget (scaled (t.delaySend.load()));
    t.filter.setParameters ((drumsynth::FilterType) t.filterType.load(), t.filterCutoff.load(), t.filterResonance.load());
    t.crusher.setParameters (t.crushBits.load(), t.crushRate.load());
}

void SynthEngine::snapIfSilent (Track& t) noexcept
{
    // Nothing playing, so jump; ramps only matter while sounding.
    if (t.voices.isActive())
        return;

    t.mix.snap();
    t.reverbMix.snap();
    t.delayMix.snap();
    t.filter.snap();
    t.filter.reset();
    t.crusher.reset();
}

void SynthEngine::updateEffects (bool snap) noexcept
{
    reverb.setParameters (drumsynth::toReverbType (reverbType.load()), reverbSize.load(), reverbTone.load());
    delay.setParameters (drumsynth::delaySeconds (drumsynth::toDelaySync (delayTime.load()), currentBpm.load()),
                         delayFeedback.load(), delayTone.load());

    // A gentle square law, so the middle of the knob is not too loud.
    auto level = [] (float v) { const float g = drumsynth::clampSend (v); return drumsynth::StereoGain { g * g, g * g }; };
    reverbReturn.setTarget (level (reverbLevel.load()));
    delayReturn.setTarget (level (delayLevel.load()));

    if (snap)
    {
        delay.snap();
        reverbReturn.snap();
        delayReturn.snap();
    }
}

void SynthEngine::prepare (double outputSampleRate)
{
    outputRate.store (outputSampleRate > 0 ? outputSampleRate : 44100.0);
    const double rate = outputRate.load();

    // Called before the audio callback starts, so touching the voices and
    // effects (and allocating their delay lines) is safe.
    for (auto& t : tracks)
    {
        t.voices.prepare (rate);
        t.mix.prepare (rate);
        t.reverbMix.prepare (rate);
        t.delayMix.prepare (rate);
        t.filter.prepare (rate);
        t.crusher.prepare (rate);
        updateTargets (t);
        t.mix.snap();
        t.reverbMix.snap();
        t.delayMix.snap();
        t.filter.snap();
        t.framesPlayed.store (-1);
    }

    reverb.prepare (rate);
    delay.prepare (rate);
    reverbReturn.prepare (rate, 0.05);
    delayReturn.prepare (rate, 0.05);
    updateEffects (true);
    effectsSounding.store (false);
}

void SynthEngine::render (float* const* outputs, int numOutputs, int numFrames,
                          const drumsynth::StepEvent* events, int numEvents, const TrackOuts* trackOuts)
{
    const auto triggers = pendingTriggers.exchange (0);
    const bool stopEverything = pendingStopAll.exchange (0) != 0;
    const int numOut = std::min (2, numOutputs);

    // The send buses hold kChunkFrames, so a longer block goes in chunks.
    // Events are sorted by offset, so each chunk takes the next run of them.
    int start = 0, firstEvent = 0;
    while (start < numFrames)
    {
        const int n = std::min (kChunkFrames, numFrames - start);
        int lastEvent = firstEvent;
        while (lastEvent < numEvents && events[lastEvent].offset < start + n)
            ++lastEvent;

        renderChunk (outputs, numOut, start, n, events + firstEvent, lastEvent - firstEvent,
                     start == 0 ? triggers : 0u, start == 0 && stopEverything, trackOuts);
        start += n;
        firstEvent = lastEvent;
    }
}

void SynthEngine::renderChunk (float* const* outputs, int numOut, int start, int numFrames,
                               const drumsynth::StepEvent* events, int numEvents, uint32_t triggers, bool stopEverything,
                               const TrackOuts* trackOuts)
{
    for (auto* bus : { &reverbBus, &delayBus })
        for (auto& ch : *bus)
            std::fill (ch.begin(), ch.begin() + numFrames, 0.0f);

    drumsynth::SendTarget sends[2];

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        auto& t = tracks[(size_t) i];

        updateTargets (t);
        snapIfSilent (t);

        // Muted or left out by solo just now: fade out what is still ringing.
        const bool silencedNow = t.silenced.load();
        if (stopEverything || (silencedNow && ! t.wasSilenced))
            t.voices.stop();
        t.wasSilenced = silencedNow;

        if ((triggers & (1u << (unsigned) i)) != 0)
            hit (t, pendingVelocity[(size_t) i].load());

        // This track's own output, or the mix.
        float* out[2] { numOut > 0 ? outputs[0] : nullptr, numOut > 1 ? outputs[1] : nullptr };
        if (trackOuts != nullptr)
            if (const auto& own = (*trackOuts)[(size_t) i]; own.left != nullptr || own.right != nullptr)
            {
                out[0] = own.left;
                out[1] = own.right;
            }

        // Render in segments, with a new hit at each event for this track.
        int cursor = 0;
        auto renderUntil = [&] (int frame)
        {
            if (frame <= cursor)
                return;

            float* segment[2] {};
            for (int ch = 0; ch < 2; ++ch)
                segment[ch] = out[ch] != nullptr ? out[ch] + start + cursor : nullptr;

            sends[0].gain = &t.reverbMix;
            sends[1].gain = &t.delayMix;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                sends[0].bus[ch] = reverbBus[ch].data() + cursor;
                sends[1].bus[ch] = delayBus[ch].data() + cursor;
            }

            t.voices.render (segment, 2, frame - cursor, &t.mix, &t.filter, &t.crusher, sends, 2);
            cursor = frame;
        };

        for (int e = 0; e < numEvents; ++e)
        {
            if (events[e].track != i)
                continue;

            renderUntil (events[e].offset - start);
            hit (t, events[e].velocity);
        }

        renderUntil (numFrames);
        snapIfSilent (t);

        t.framesPlayed.store (t.voices.getFramesPlayed());
    }

    // The shared effects, added on top of the dry mix.
    updateEffects (false);
    if (stopEverything)
    {
        reverb.clear();
        delay.clear();
    }

    reverb.process (reverbBus[0].data(), reverbBus[1].data(), numFrames);
    delay.process (delayBus[0].data(), delayBus[1].data(), numFrames);

    for (auto [bus, ret] : { std::pair { &reverbBus, &reverbReturn }, std::pair { &delayBus, &delayReturn } })
    {
        for (int f = 0; f < numFrames; ++f)
        {
            const auto g = ret->next();
            for (int ch = 0; ch < numOut; ++ch)
                if (outputs[ch] != nullptr)
                    outputs[ch][start + f] += (ch == 0 ? g.left : g.right) * (*bus)[(size_t) ch][(size_t) f];
        }
    }

    effectsSounding.store (reverb.isActive() || delay.isActive());
}
