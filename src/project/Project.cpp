#include "Project.h"

namespace project
{
namespace
{
// Filter types are saved by name so the file stays readable.
juce::String filterTypeName (drumsynth::FilterType type)
{
    switch (type)
    {
        case drumsynth::FilterType::lowPass: return "lowpass";
        case drumsynth::FilterType::highPass: return "highpass";
        case drumsynth::FilterType::bandPass: return "bandpass";
        case drumsynth::FilterType::off: break;
    }
    return "off";
}

drumsynth::FilterType filterTypeFromName (const juce::String& name)
{
    if (name == "lowpass") return drumsynth::FilterType::lowPass;
    if (name == "highpass") return drumsynth::FilterType::highPass;
    if (name == "bandpass") return drumsynth::FilterType::bandPass;
    return drumsynth::FilterType::off;
}

drumsynth::NoteValue toNoteValue (int value)
{
    switch (value)
    {
        case 4: return drumsynth::NoteValue::quarter;
        case 8: return drumsynth::NoteValue::eighth;
        default: return drumsynth::NoteValue::sixteenth;
    }
}

// Parameters are saved by id ("tune": 50), so engines can gain parameters
// later without breaking older files.
juce::var soundToVar (const drumsynth::TrackSound& sound)
{
    const auto& spec = drumsynth::engineSpec (sound.engine);
    auto* params = new juce::DynamicObject();
    for (int i = 0; i < spec.numParams; ++i)
        params->setProperty (spec.params[(size_t) i].id, sound.params[(size_t) i]);
    return juce::var (params);
}

drumsynth::TrackSound varToSound (const juce::var& engineId, const juce::var& params, const drumsynth::TrackSound& fallback)
{
    if (! engineId.isString())
        return fallback;

    const auto type = drumsynth::engineFromId (engineId.toString().toRawUTF8(), fallback.engine);
    drumsynth::TrackSound sound { type, drumsynth::defaultParams (type) };
    const auto& spec = drumsynth::engineSpec (type);

    for (int i = 0; i < spec.numParams; ++i)
    {
        const auto& p = spec.params[(size_t) i];
        const auto value = params.getProperty (p.id, {});
        if (value.isDouble() || value.isInt() || value.isInt64())
            sound.params[(size_t) i] = drumsynth::clampParam (type, i, (float) value);
    }
    return sound;
}
} // namespace

juce::String cleanTrackName (const juce::String& name)
{
    return name.replaceCharacters ("\r\n\t", "   ").trim().substring (0, maxTrackNameLength).trim();
}

juce::String displayTrackName (int track, const juce::String& name)
{
    return name.isNotEmpty() ? name : "Track " + juce::String (track + 1);
}

juce::String customTrackName (int track, const juce::String& name)
{
    const auto cleaned = cleanTrackName (name);
    return cleaned == displayTrackName (track, {}) ? juce::String() : cleaned;
}

juce::File withExtension (const juce::File& chosen)
{
    return chosen.hasFileExtension (extension) ? chosen : chosen.withFileExtension (extension);
}

juce::var toVar (const ProjectState& state)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "DrumSynth");
    root->setProperty ("version", formatVersion);
    root->setProperty ("bpm", state.bpm);

    juce::Array<juce::var> tracks;
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto& t = state.tracks[(size_t) i];
        auto* o = new juce::DynamicObject();

        o->setProperty ("engine", drumsynth::engineSpec (t.sound.engine).id);
        o->setProperty ("params", soundToVar (t.sound));
        o->setProperty ("noteValue", static_cast<int> (t.noteValue));
        o->setProperty ("steps", t.numSteps);
        o->setProperty ("pattern", juce::String::toHexString ((juce::int64) t.stepMask));
        o->setProperty ("swing", drumsynth::clampSwing (t.swing));
        o->setProperty ("muted", t.muted);
        o->setProperty ("soloed", t.soloed);
        o->setProperty ("volumeDb", t.volumeDb);
        o->setProperty ("pan", t.pan);
        o->setProperty ("filterType", filterTypeName (t.filterType));
        o->setProperty ("filterCutoffHz", t.filterCutoff);
        o->setProperty ("filterResonance", t.filterResonance);
        o->setProperty ("crushBits", t.crushBits);
        o->setProperty ("crushRateHz", t.crushRate);
        o->setProperty ("reverbSend", t.reverbSend);
        o->setProperty ("delaySend", t.delaySend);
        if (const auto name = cleanTrackName (t.name); name.isNotEmpty())
            o->setProperty ("name", name);
        tracks.add (juce::var (o));
    }
    root->setProperty ("tracks", tracks);

    const auto fx = drumsynth::clampSendFx (state.effects);
    auto* reverb = new juce::DynamicObject();
    reverb->setProperty ("type", drumsynth::reverbTypeSpec (fx.reverbType).id);
    reverb->setProperty ("size", fx.reverbSize);
    reverb->setProperty ("tone", fx.reverbTone);
    reverb->setProperty ("level", fx.reverbLevel);
    auto* delay = new juce::DynamicObject();
    delay->setProperty ("time", drumsynth::delaySyncSpec (fx.delayTime).id);
    delay->setProperty ("feedback", fx.delayFeedback);
    delay->setProperty ("tone", fx.delayTone);
    delay->setProperty ("level", fx.delayLevel);
    root->setProperty ("reverb", juce::var (reverb));
    root->setProperty ("delay", juce::var (delay));
    return juce::var (root);
}

juce::String save (const ProjectState& state, const juce::File& file)
{
    if (file.isDirectory())
        return file.getFileName() + " is a folder, not a project file.";

    if (const auto result = file.getParentDirectory().createDirectory(); result.failed())
        return "Could not create " + file.getParentDirectory().getFullPathName() + ": " + result.getErrorMessage();

    // Write to a temp file first so a failed save never leaves a half-written project.
    juce::TemporaryFile temp (file);
    if (! temp.getFile().replaceWithText (juce::JSON::toString (toVar (state))) || ! temp.overwriteTargetFileWithTemporary())
        return "Could not write " + file.getFullPathName() + ".";

    return {};
}

juce::String load (const juce::File& file, ProjectState& state)
{
    if (! file.existsAsFile())
        return file.getFileName() + " could not be found.";

    juce::var root;
    if (const auto result = juce::JSON::parse (file.loadFileAsString(), root); result.failed())
        return file.getFileName() + " could not be read: " + result.getErrorMessage();

    if (root.getProperty ("app", {}).toString() != "DrumSynth")
        return file.getFileName() + " is not a DrumSynth project.";

    return fromVar (root, state);
}

juce::String fromVar (const juce::var& root, ProjectState& state)
{
    if ((int) root.getProperty ("version", 0) > formatVersion)
        return "This project was saved by a newer version of DrumSynth.";

    ProjectState loaded;
    loaded.bpm = drumsynth::clampBpm ((double) root.getProperty ("bpm", 120.0));

    if (const auto* tracks = root.getProperty ("tracks", {}).getArray())
    {
        for (int i = 0; i < drumsynth::kNumTracks && i < tracks->size(); ++i)
        {
            const auto& v = tracks->getReference (i);
            auto& t = loaded.tracks[(size_t) i];

            t.sound = varToSound (v.getProperty ("engine", {}), v.getProperty ("params", {}), t.sound);
            t.noteValue = toNoteValue (v.getProperty ("noteValue", 16));
            t.numSteps = drumsynth::clampSteps (v.getProperty ("steps", 16));
            t.stepMask = (uint32_t) v.getProperty ("pattern", "0").toString().getHexValue64();
            // No swing (projects from before there was a knob): straight.
            t.swing = drumsynth::clampSwing ((double) v.getProperty ("swing", drumsynth::kStraightSwing));
            t.muted = v.getProperty ("muted", false);
            t.soloed = v.getProperty ("soloed", false);
            t.volumeDb = drumsynth::clampVolumeDb ((float) v.getProperty ("volumeDb", drumsynth::kDefaultVolumeDb));
            t.pan = drumsynth::clampPan ((float) v.getProperty ("pan", 0.0f));
            t.filterType = filterTypeFromName (v.getProperty ("filterType", "off").toString());
            t.filterCutoff = drumsynth::clampCutoff ((float) v.getProperty ("filterCutoffHz", drumsynth::kDefaultCutoffHz));
            t.filterResonance = drumsynth::clampResonance ((float) v.getProperty ("filterResonance", drumsynth::kDefaultResonance));
            t.crushBits = drumsynth::clampCrushBits ((float) v.getProperty ("crushBits", drumsynth::kMaxCrushBits));
            t.crushRate = drumsynth::clampCrushRate ((float) v.getProperty ("crushRateHz", drumsynth::kMaxCrushRateHz));
            t.reverbSend = drumsynth::clampSend ((float) v.getProperty ("reverbSend", 0.0f));
            t.delaySend = drumsynth::clampSend ((float) v.getProperty ("delaySend", 0.0f));
            t.name = cleanTrackName (v.getProperty ("name", {}).toString());
        }
    }

    // The shared effects; anything missing keeps its default.
    auto& fx = loaded.effects;
    const auto reverb = root.getProperty ("reverb", {});
    const auto delay = root.getProperty ("delay", {});
    // No type (projects from before there was a choice): Hall, the reverb they were made with.
    fx.reverbType = drumsynth::reverbTypeFromId (reverb.getProperty ("type", {}).toString().toRawUTF8(), drumsynth::ReverbType::hall);
    fx.reverbSize = (float) reverb.getProperty ("size", fx.reverbSize);
    fx.reverbTone = (float) reverb.getProperty ("tone", fx.reverbTone);
    fx.reverbLevel = (float) reverb.getProperty ("level", fx.reverbLevel);
    fx.delayTime = drumsynth::delaySyncFromId (delay.getProperty ("time", {}).toString().toRawUTF8(), fx.delayTime);
    fx.delayFeedback = (float) delay.getProperty ("feedback", fx.delayFeedback);
    fx.delayTone = (float) delay.getProperty ("tone", fx.delayTone);
    fx.delayLevel = (float) delay.getProperty ("level", fx.delayLevel);
    fx = drumsynth::clampSendFx (fx);

    state = loaded;
    return {};
}
} // namespace project
