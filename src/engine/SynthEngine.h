#pragma once

#include "DrumSynth.h"
#include "MidiMap.h"
#include "Mixer.h"
#include "Sequencer.h"
#include "TrackFx.h"

#include <array>
#include <atomic>
#include <cstdint>

// The six synth tracks and their voices.
//
// Threads: the message thread edits sounds and the mix; the MIDI thread
// queues hits; the audio thread renders. Everything shared is atomic, so
// nothing blocks and nothing is allocated on the audio thread.
class SynthEngine
{
public:
    SynthEngine();

    // --- Message thread -----------------------------------------------------

    // The track's engine and its parameter values. A hit reads them when it
    // starts, so a change is heard from the next hit on.
    drumsynth::TrackSound getSound (int track) const;
    void setSound (int track, const drumsynth::TrackSound& sound);

    drumsynth::EngineType getEngine (int track) const { return drumsynth::toEngineType (tracks[(size_t) track].engine.load()); }
    // Switches engine; the parameters go to that engine's defaults.
    void setEngine (int track, drumsynth::EngineType type);

    float getParam (int track, int index) const { return tracks[(size_t) track].params[(size_t) index].load(); }
    void setParam (int track, int index, float value);

    // Volume in dB (drumsynth::kMinVolumeDb = silent) and pan (-1 left .. +1
    // right). Changes glide over ~20 ms on the audio thread, so they never click.
    float getVolumeDb (int track) const { return tracks[(size_t) track].volumeDb.load(); }
    void setVolumeDb (int track, float db);
    float getPan (int track) const { return tracks[(size_t) track].pan.load(); }
    void setPan (int track, float pan);

    // Filter type, cutoff (20 Hz..20 kHz) and resonance (0..1). Cutoff and
    // resonance glide over ~20 ms and type changes crossfade, so moves never click.
    drumsynth::FilterType getFilterType (int track) const { return (drumsynth::FilterType) tracks[(size_t) track].filterType.load(); }
    float getFilterCutoff (int track) const { return tracks[(size_t) track].filterCutoff.load(); }
    float getFilterResonance (int track) const { return tracks[(size_t) track].filterResonance.load(); }
    void setFilter (int track, drumsynth::FilterType type, float cutoffHz, float resonance);

    // Frames since the track's latest hit, or -1 when it is silent (for the
    // sound editor's play cursor).
    int64_t getFramesPlayed (int track) const { return tracks[(size_t) track].framesPlayed.load(); }

    // --- Any thread ---------------------------------------------------------

    void trigger (int track, float velocity);
    void stopAll();

    // Mute and solo: when a track becomes silenced, any sound it is still
    // playing fades out at once (in a few milliseconds) instead of ringing on.
    // The sequencer stops triggering it separately (Sequencer::setMuted).
    // Hits played after that (e.g. from MIDI) still sound.
    void setSilenced (int track, bool silenced);

    // --- Audio thread -------------------------------------------------------

    void prepare (double outputSampleRate);
    // Renders all tracks. events (sorted by offset) trigger tracks at exact
    // frames inside the block, for the step sequencer.
    void render (float* const* outputs, int numOutputs, int numFrames,
                 const drumsynth::StepEvent* events = nullptr, int numEvents = 0);

private:
    struct Track
    {
        std::atomic<int> engine { 0 };
        std::array<std::atomic<float>, drumsynth::kMaxParams> params {};
        std::atomic<float> volumeDb { drumsynth::kDefaultVolumeDb }, pan { 0.0f };
        std::atomic<int> filterType { (int) drumsynth::FilterType::off };
        std::atomic<float> filterCutoff { drumsynth::kDefaultCutoffHz }, filterResonance { drumsynth::kDefaultResonance };
        std::atomic<bool> silenced { false };
        std::atomic<int64_t> framesPlayed { -1 };
        bool wasSilenced = false;      // audio thread only
        drumsynth::DrumTrack voices;   // audio thread only
        drumsynth::GainRamp mix;       // audio thread only
        drumsynth::TrackFilter filter; // audio thread only
    };

    drumsynth::ParamValues readParams (const Track& t) const noexcept;
    void hit (Track& t, float velocity) noexcept;

    std::array<Track, drumsynth::kNumTracks> tracks;

    std::atomic<uint32_t> pendingTriggers { 0 }, pendingStopAll { 0 };
    std::array<std::atomic<float>, drumsynth::kNumTracks> pendingVelocity {};
    std::atomic<double> outputRate { 44100.0 };
};
