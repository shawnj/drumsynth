#include "session/SynthSession.h"

#include <juce_audio_basics/juce_audio_basics.h>

SynthSession::SynthSession()
{
    setBpm (120.0);
    setMidiMap ({});
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        pushPattern (i);
}

void SynthSession::setBpm (double newBpm)
{
    newBpm = drumsynth::clampBpm (newBpm);
    bpm = newBpm;
    sequencer.setBpm (newBpm);
    engine.setBpm (newBpm);
}

SynthSession::Lane SynthSession::getLane (int track) const
{
    const juce::ScopedLock sl (lock);
    return lanes[(size_t) track];
}

void SynthSession::setPlaying (bool shouldPlay)
{
    sequencer.setPlaying (shouldPlay);
    if (! shouldPlay)
        engine.stopAll();
}

void SynthSession::setPattern (int track, drumsynth::NoteValue noteValue, int numSteps, uint32_t stepMask)
{
    const juce::ScopedLock sl (lock);
    auto& lane = lanes[(size_t) track];
    lane.noteValue = noteValue;
    lane.numSteps = drumsynth::clampSteps (numSteps);
    lane.stepMask = stepMask & drumsynth::lowBits (lane.numSteps);
    pushPattern (track);
}

void SynthSession::pushPattern (int track)
{
    const auto& lane = lanes[(size_t) track];
    sequencer.setPattern (track, lane.stepMask, lane.numSteps, lane.noteValue);
}

void SynthSession::setMuted (int track, bool shouldBeMuted)
{
    muted[(size_t) track] = shouldBeMuted;
    updateMuteSolo();
}

void SynthSession::setSoloed (int track, bool shouldBeSoloed)
{
    soloed[(size_t) track] = shouldBeSoloed;
    updateMuteSolo();
}

bool SynthSession::anySoloed() const
{
    for (const auto& s : soloed)
        if (s.load())
            return true;
    return false;
}

bool SynthSession::isSilencedBySolo (int track) const
{
    return anySoloed() && ! isSoloed (track);
}

void SynthSession::updateMuteSolo()
{
    const bool solo = anySoloed();

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const bool silenced = ! drumsynth::isTrackAudible (isMuted (i), isSoloed (i), solo);
        sequencer.setMuted (i, silenced);
        engine.setSilenced (i, silenced); // cut what is ringing right away
    }
}

void SynthSession::setTrackName (int track, const juce::String& name)
{
    const juce::ScopedLock sl (lock);
    lanes[(size_t) track].name = project::customTrackName (track, name);
}

juce::String SynthSession::getDisplayName (int track) const
{
    const juce::ScopedLock sl (lock);
    return project::displayTrackName (track, lanes[(size_t) track].name);
}

juce::File SynthSession::getProjectFile() const
{
    const juce::ScopedLock sl (lock);
    return projectFile;
}

void SynthSession::setProjectFile (const juce::File& file)
{
    const juce::ScopedLock sl (lock);
    projectFile = file;
}

drumsynth::MidiMap SynthSession::getMidiMap() const
{
    drumsynth::MidiMap map;
    map.channel = midiChannel.load();
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        map.notes[(size_t) i] = midiNotes[(size_t) i].load();
    return map;
}

void SynthSession::setMidiMap (const drumsynth::MidiMap& map)
{
    midiChannel = map.channel;
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        midiNotes[(size_t) i] = map.notes[(size_t) i];
}

bool SynthSession::hasContent() const
{
    const juce::ScopedLock sl (lock);
    const ProjectState fresh;
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto sound = engine.getSound (i);
        const auto& freshSound = fresh.tracks[(size_t) i].sound;
        const auto& lane = lanes[(size_t) i];
        if (lane.stepMask != 0 || lane.name.isNotEmpty() || sound.engine != freshSound.engine || sound.params != freshSound.params)
            return true;
    }
    return false;
}

void SynthSession::reset()
{
    apply (ProjectState());
}

ProjectState SynthSession::capture() const
{
    const juce::ScopedLock sl (lock);
    ProjectState state;
    state.bpm = bpm;

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        auto& t = state.tracks[(size_t) i];
        const auto& lane = lanes[(size_t) i];

        t.sound = engine.getSound (i);
        t.noteValue = lane.noteValue;
        t.numSteps = lane.numSteps;
        t.stepMask = lane.stepMask;
        t.swing = sequencer.getSwing (i);
        t.muted = isMuted (i);
        t.soloed = isSoloed (i);
        t.volumeDb = engine.getVolumeDb (i);
        t.pan = engine.getPan (i);
        t.filterType = engine.getFilterType (i);
        t.filterCutoff = engine.getFilterCutoff (i);
        t.filterResonance = engine.getFilterResonance (i);
        t.crushBits = engine.getCrushBits (i);
        t.crushRate = engine.getCrushRate (i);
        t.reverbSend = engine.getReverbSend (i);
        t.delaySend = engine.getDelaySend (i);
        t.name = lane.name;
    }

    state.effects = engine.getSendFx();
    return state;
}

void SynthSession::apply (const ProjectState& state)
{
    const juce::ScopedLock sl (lock);
    setPlaying (false);

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto& t = state.tracks[(size_t) i];
        engine.setSound (i, t.sound);
        engine.setVolumeDb (i, t.volumeDb);
        engine.setPan (i, t.pan);
        engine.setFilter (i, t.filterType, t.filterCutoff, t.filterResonance);
        engine.setCrush (i, t.crushBits, t.crushRate);
        engine.setSends (i, t.reverbSend, t.delaySend);
        sequencer.setSwing (i, t.swing);
        setPattern (i, t.noteValue, t.numSteps, t.stepMask);
        setTrackName (i, t.name);
        muted[(size_t) i] = t.muted;
        soloed[(size_t) i] = t.soloed;
    }

    updateMuteSolo();
    engine.setSendFx (state.effects);
    setBpm (state.bpm);
    projectFile = juce::File();
    ++generation;
}

exporter::Pattern SynthSession::capturePattern() const
{
    const auto state = capture();
    exporter::Pattern p;
    p.bpm = state.bpm;
    p.effects = state.effects;

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        auto& t = p.tracks[(size_t) i];
        const auto& s = state.tracks[(size_t) i];

        t.sound = s.sound;
        t.volumeDb = s.volumeDb;
        t.pan = s.pan;
        t.filterType = s.filterType;
        t.filterCutoff = s.filterCutoff;
        t.filterResonance = s.filterResonance;
        t.crushBits = s.crushBits;
        t.crushRate = s.crushRate;
        t.reverbSend = s.reverbSend;
        t.delaySend = s.delaySend;
        t.noteValue = s.noteValue;
        t.numSteps = s.numSteps;
        t.stepMask = s.stepMask;
        t.swing = s.swing;
        t.muted = s.muted;
        t.soloed = s.soloed;
        t.name = project::displayTrackName (i, s.name);
    }

    return p;
}

void SynthSession::meterOutput (const float* const* channels, int numChannels, int numFrames)
{
    float peak = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        if (channels[ch] != nullptr)
            peak = juce::jmax (peak, juce::FloatVectorOperations::findMaximum (channels[ch], numFrames),
                               -juce::FloatVectorOperations::findMinimum (channels[ch], numFrames));

    auto previous = outputPeak.load();
    while (peak > previous && ! outputPeak.compare_exchange_weak (previous, peak)) {}
}
