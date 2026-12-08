#include "MainComponent.h"

#include "Timing.h"
#include "ui/ExportComponent.h"
#include "ui/SettingsComponent.h"

namespace
{
juce::File projectsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("DrumSynth").getChildFile ("Projects");
}
} // namespace

MainComponent::MainComponent()
{
    updateMidiMap (settings.getMidiMap());

    // Transport
    transport.onSettings = [this] { openSettings(); };
    transport.onExport = [this] { openExport(); };
    transport.onProject = [this] (juce::Component& button) { showProjectMenu (button); };
    transport.onPlayStateChanged = [this] (bool shouldPlay)
    {
        sequencer.setPlaying (shouldPlay);
        if (! shouldPlay)
            engine.stopAll();
    };
    transport.onBpmChanged = [this] (double bpm)
    {
        sequencer.setBpm (bpm);
        engine.setBpm (bpm);
    };
    sequencer.setBpm (transport.getBpm());
    engine.setBpm (transport.getBpm());
    addAndMakeVisible (transport);

    // Track tabs
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        auto& tab = trackTabs[(size_t) i];
        tab.setButtonText ("Track " + juce::String (i + 1));
        tab.setClickingTogglesState (true);
        tab.setRadioGroupId (1001);
        tab.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4da3ff));
        tab.onClick = [this, i] { selectTrack (i); };
        addAndMakeVisible (tab);
    }

    soundEditor.onPreview = [this] { previewTrack(); };
    soundEditor.onEngineChanged = [this] (int track) { soundNameChanged (track); };
    addAndMakeVisible (soundEditor);

    effectsPanel.setSettings (engine.getSendFx());
    effectsPanel.onChange = [this] (const drumsynth::SendFxSettings& fx) { engine.setSendFx (fx); };
    addAndMakeVisible (effectsPanel);

    // Drum-player lanes
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        lanes[(size_t) i] = std::make_unique<LaneRow> (i);
        lanes[(size_t) i]->onSelect = [this] (int index) { selectTrack (index); };
        lanes[(size_t) i]->onPatternChanged = [this] (int index) { pushPattern (index); };
        lanes[(size_t) i]->onMuteChanged = [this] (int, bool) { updateMuteSolo(); };
        lanes[(size_t) i]->onSoloChanged = [this] (int, bool) { updateMuteSolo(); };
        lanes[(size_t) i]->onMixChanged = [this] (int index, float volumeDb, float pan)
        {
            engine.setVolumeDb (index, volumeDb);
            engine.setPan (index, pan);
        };
        lanes[(size_t) i]->onNameChanged = [this] (int index, const juce::String& name) { trackNameChanged (index, name); };
        addAndMakeVisible (*lanes[(size_t) i]);
        soundNameChanged (i);
    }

    selectTrack (0);

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        pushPattern (i);

    // Audio (output only) and MIDI devices. Restore the last setup if there is one.
    const auto savedState = settings.getAudioDeviceState();
    const auto error = deviceManager.initialise (0, 2, savedState.get(), true);
    if (error.isNotEmpty())
    {
        DBG ("Audio device error: " << error);
    }

    if (savedState == nullptr)
        for (const auto& input : juce::MidiInput::getAvailableDevices())
            deviceManager.setMidiInputDeviceEnabled (input.identifier, true);

    deviceManager.addAudioCallback (this);
    deviceManager.addMidiInputDeviceCallback ({}, this); // all enabled MIDI inputs
    deviceManager.addChangeListener (this);

    setWantsKeyboardFocus (true);
    setSize (1100, 860);
    startTimerHz (30);

    // Reopen the project from last time, if it still exists.
    if (const auto last = settings.getLastProject(); last.existsAsFile())
        if (applyProject (last).isNotEmpty())
            resetTracks();
}

MainComponent::~MainComponent()
{
    stopTimer();
    deviceManager.removeChangeListener (this);
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    deviceManager.removeAudioCallback (this);

    if (settingsWindow != nullptr)
        delete settingsWindow.getComponent();
    if (exportWindow != nullptr)
        delete exportWindow.getComponent();
}

// ---------------------------------------------------------------------------
// Audio thread

void MainComponent::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    sampleRate.store (device->getCurrentSampleRate());
    engine.prepare (device->getCurrentSampleRate());
}

void MainComponent::audioDeviceStopped() {}

void MainComponent::audioDeviceIOCallbackWithContext (const float* const*, int,
                                                      float* const* outputChannelData, int numOutputChannels,
                                                      int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);

    // Steps that start in this block, then render with them at exact frames.
    std::array<drumsynth::StepEvent, 128> events;
    const int numEvents = sequencer.advance (sampleRate.load(), numSamples, events.data(), (int) events.size());
    engine.render (outputChannelData, numOutputChannels, numSamples, events.data(), numEvents);

    float peak = 0.0f;
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            peak = juce::jmax (peak, juce::FloatVectorOperations::findMaximum (outputChannelData[ch], numSamples),
                               -juce::FloatVectorOperations::findMinimum (outputChannelData[ch], numSamples));

    // Keep the highest peak until the UI reads it.
    auto previous = outputPeak.load();
    while (peak > previous && ! outputPeak.compare_exchange_weak (previous, peak)) {}
}

void MainComponent::pushPattern (int track)
{
    const auto& lane = *lanes[(size_t) track];
    sequencer.setPattern (track, lane.getStepMask(), lane.getNumSteps(), lane.getNoteValue());
    sequencer.setSwing (track, lane.getSwing());
}

// ---------------------------------------------------------------------------
// MIDI thread

void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    // Drum hits are one-shots, so note-offs are ignored.
    if (! message.isNoteOn())
        return;

    drumsynth::MidiMap map;
    map.channel = midiChannel.load();
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        map.notes[(size_t) i] = midiNotes[(size_t) i].load();

    const int track = map.trackForNote (message.getNoteNumber(), message.getChannel());
    if (track < 0)
        return;

    engine.trigger (track, message.getFloatVelocity());
    midiHits.fetch_or (1u << (unsigned) track);
}

void MainComponent::updateMidiMap (const drumsynth::MidiMap& map)
{
    midiChannel.store (map.channel);
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        midiNotes[(size_t) i].store (map.notes[(size_t) i]);
}

// ---------------------------------------------------------------------------
// Message thread

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // The device setup changed (from Settings, or a device was unplugged).
    const auto state = deviceManager.createStateXml();
    settings.setAudioDeviceState (state.get());
}

void MainComponent::timerCallback()
{
    transport.setOutputLevel (outputPeak.exchange (0.0f));
    soundEditor.setOutputSampleRate (sampleRate.load());
    soundEditor.updatePlayPosition();

    const auto hits = midiHits.exchange (0);
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        if ((hits & (1u << (unsigned) i)) != 0)
            lanes[(size_t) i]->flash();

    // Each lane counts its own steps against the shared beat clock.
    const bool isPlaying = sequencer.isPlaying();
    const auto beats = sequencer.getBeatPosition();

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        lanes[(size_t) i]->setPlayheadStep (isPlaying ? sequencer.stepAt (i, beats) : -1);
}

void MainComponent::selectTrack (int index)
{
    selectedTrack = index;
    trackTabs[(size_t) index].setToggleState (true, juce::dontSendNotification);
    soundEditor.setTrackIndex (index);
    soundEditor.setTrackName (project::displayTrackName (index, lanes[(size_t) index]->getTrackName()));

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        lanes[(size_t) i]->setSelected (i == index);
}

void MainComponent::openSettings()
{
    if (settingsWindow != nullptr)
    {
        settingsWindow->toFront (true);
        return;
    }

    auto content = std::make_unique<SettingsComponent> (deviceManager, settings);
    content->onMidiMapChanged = [this] (const drumsynth::MidiMap& map) { updateMidiMap (map); };
    content->setSize (SettingsComponent::preferredWidth, SettingsComponent::preferredHeight);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (content.release());
    options.dialogTitle = "Settings";
    options.dialogBackgroundColour = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.componentToCentreAround = this;

    settingsWindow = options.launchAsync();
}

void MainComponent::trackNameChanged (int track, const juce::String& name)
{
    const auto display = project::displayTrackName (track, name);
    trackTabs[(size_t) track].setButtonText (display);
    trackTabs[(size_t) track].setTooltip (display + " (double-click its name in the lane to rename)");
    if (track == selectedTrack)
        soundEditor.setTrackName (display);
}

void MainComponent::soundNameChanged (int track)
{
    lanes[(size_t) track]->setSoundName (drumsynth::engineSpec (engine.getEngine (track)).name);
}

void MainComponent::previewTrack()
{
    engine.trigger (selectedTrack, 1.0f);
}

// ---------------------------------------------------------------------------
// Projects

bool MainComponent::hasContent() const
{
    // Anything that differs from a new project: steps, names or sounds.
    const auto current = captureProject();
    const ProjectState fresh;
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto& a = current.tracks[(size_t) i];
        const auto& b = fresh.tracks[(size_t) i];
        if (a.stepMask != 0 || a.name.isNotEmpty() || a.sound.engine != b.sound.engine || a.sound.params != b.sound.params)
            return true;
    }
    return false;
}

void MainComponent::showProjectMenu (juce::Component& button)
{
    juce::PopupMenu menu;
    menu.addItem ("New Project", [this] { newProject(); });
    menu.addItem ("Open Project...", [this] { openProject(); });
    menu.addSeparator();
    menu.addItem ("Save Project", [this] { saveProject (false); });
    menu.addItem ("Save Project As...", [this] { saveProject (true); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button));
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto cmd = juce::ModifierKeys::commandModifier;

    if (key == juce::KeyPress ('s', cmd | juce::ModifierKeys::shiftModifier, 0)) { saveProject (true); return true; }
    if (key == juce::KeyPress ('s', cmd, 0)) { saveProject (false); return true; }
    if (key == juce::KeyPress ('o', cmd, 0)) { openProject(); return true; }
    if (key == juce::KeyPress ('n', cmd, 0)) { newProject(); return true; }
    if (key == juce::KeyPress::spaceKey)
    {
        transport.togglePlay();
        return true;
    }
    return false;
}

void MainComponent::parentHierarchyChanged()
{
    updateWindowTitle();
}

void MainComponent::updateWindowTitle()
{
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName (projectFile == juce::File()
                             ? juce::String ("DrumSynth")
                             : projectFile.getFileNameWithoutExtension() + " - DrumSynth");
}

// Works out which lanes the sequencer plays from every lane's mute and solo.
void MainComponent::updateMuteSolo()
{
    bool anySoloed = false;
    for (const auto& lane : lanes)
        anySoloed = anySoloed || (lane != nullptr && lane->isSoloed());

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        auto* lane = lanes[(size_t) i].get();
        if (lane == nullptr)
            continue;
        const bool silenced = ! drumsynth::isTrackAudible (lane->isMuted(), lane->isSoloed(), anySoloed);
        sequencer.setMuted (i, silenced);
        engine.setSilenced (i, silenced); // cut what is ringing right away
        lane->setSilencedBySolo (anySoloed && ! lane->isSoloed());
    }
}

void MainComponent::applyState (const ProjectState& state)
{
    transport.setPlaying (false);
    sequencer.setPlaying (false);
    engine.stopAll();

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto& t = state.tracks[(size_t) i];
        engine.setSound (i, t.sound);
        engine.setFilter (i, t.filterType, t.filterCutoff, t.filterResonance);
        engine.setCrush (i, t.crushBits, t.crushRate);
        engine.setSends (i, t.reverbSend, t.delaySend);
        lanes[(size_t) i]->setState (t.noteValue, t.numSteps, t.stepMask, t.muted, t.volumeDb, t.pan, t.soloed, t.swing);
        lanes[(size_t) i]->setTrackName (t.name);
        trackNameChanged (i, t.name);
        soundNameChanged (i);
    }

    engine.setSendFx (state.effects);
    effectsPanel.setSettings (state.effects);

    transport.setBpm (state.bpm);
    sequencer.setBpm (state.bpm);
    engine.setBpm (state.bpm);
    selectTrack (0);
    soundEditor.soundChanged();
}

void MainComponent::resetTracks()
{
    applyState (ProjectState());
    projectFile = juce::File();
    updateWindowTitle();
}

void MainComponent::newProject()
{
    if (! hasContent())
    {
        resetTracks();
        settings.setLastProject ({});
        return;
    }

    const auto options = juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::QuestionIcon)
                             .withTitle ("New project")
                             .withMessage ("Start again from the default kit with empty patterns? Anything not saved will be lost.")
                             .withButton ("Clear", 1)
                             .withButton ("Cancel", 0)
                             .withAssociatedComponent (this);

    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<MainComponent> (this)] (int result)
    {
        if (result == 1 && safe != nullptr)
        {
            safe->resetTracks();
            safe->settings.setLastProject ({});
        }
    });
}

ProjectState MainComponent::captureProject() const
{
    ProjectState state;
    state.bpm = transport.getBpm();

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        auto& t = state.tracks[(size_t) i];
        const auto& lane = *lanes[(size_t) i];

        t.sound = engine.getSound (i);
        t.noteValue = lane.getNoteValue();
        t.numSteps = lane.getNumSteps();
        t.stepMask = lane.getStepMask();
        t.swing = lane.getSwing();
        t.muted = lane.isMuted();
        t.soloed = lane.isSoloed();
        t.volumeDb = lane.getVolumeDb();
        t.pan = lane.getPan();
        t.filterType = engine.getFilterType (i);
        t.filterCutoff = engine.getFilterCutoff (i);
        t.filterResonance = engine.getFilterResonance (i);
        t.crushBits = engine.getCrushBits (i);
        t.crushRate = engine.getCrushRate (i);
        t.reverbSend = engine.getReverbSend (i);
        t.delaySend = engine.getDelaySend (i);
        t.name = lane.getTrackName();
    }

    state.effects = engine.getSendFx();
    return state;
}

juce::String MainComponent::applyProject (const juce::File& file)
{
    ProjectState state;
    if (const auto error = project::load (file, state); error.isNotEmpty())
        return error;

    applyState (state);
    projectFile = file;
    settings.setLastProject (file);
    updateWindowTitle();
    return {};
}

void MainComponent::openProjectFile (const juce::File& file)
{
    if (const auto error = applyProject (file); error.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not open project", error, {}, this);
}

void MainComponent::openProject()
{
    projectsFolder().createDirectory();
    fileChooser = std::make_unique<juce::FileChooser> ("Open a DrumSynth project", projectsFolder(), "*.drumsynth");
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& chooser)
                              {
                                  const auto file = chooser.getResult();
                                  if (file != juce::File())
                                      openProjectFile (file);
                              });
}

void MainComponent::saveProject (bool chooseLocation)
{
    auto writeTo = [this] (const juce::File& file)
    {
        if (const auto error = project::save (captureProject(), file); error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not save project",
                                                    error, {}, this);
            return;
        }

        projectFile = file;
        settings.setLastProject (file);
        updateWindowTitle();
    };

    if (! chooseLocation && projectFile != juce::File())
    {
        writeTo (projectFile);
        return;
    }

    const auto suggested = projectFile != juce::File() ? projectFile : projectsFolder().getChildFile ("Untitled.drumsynth");
    projectsFolder().createDirectory();

    fileChooser = std::make_unique<juce::FileChooser> ("Save DrumSynth project", suggested, "*.drumsynth");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [writeTo] (const juce::FileChooser& chooser)
                              {
                                  const auto chosen = chooser.getResult();
                                  if (chosen != juce::File())
                                      writeTo (project::withExtension (chosen));
                              });
}

void MainComponent::openFiles (const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (f.unquoted()));
        if (file.existsAsFile() && file.hasFileExtension (project::extension))
        {
            openProjectFile (file);
            return;
        }
    }
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension (project::extension))
            return true;
    return false;
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    openFiles (files);
}

// ---------------------------------------------------------------------------
// Layout

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (12);

    transport.setBounds (area.removeFromTop (48));
    area.removeFromTop (12);

    auto tabs = area.removeFromTop (32);
    for (auto& tab : trackTabs)
    {
        tab.setBounds (tabs.removeFromLeft (120));
        tabs.removeFromLeft (8);
    }
    area.removeFromTop (6);

    // Lanes take a fixed height at the bottom; the sound editor gets the rest.
    constexpr int laneHeight = 62, laneGap = 8;
    auto lanesArea = area.removeFromBottom (drumsynth::kNumTracks * (laneHeight + laneGap));
    area.removeFromBottom (6);
    effectsPanel.setBounds (area.removeFromBottom (EffectsPanel::preferredHeight));
    area.removeFromBottom (6);
    soundEditor.setBounds (area);

    for (auto& lane : lanes)
    {
        lanesArea.removeFromTop (laneGap);
        lane->setBounds (lanesArea.removeFromTop (laneHeight));
    }
}

// ---------------------------------------------------------------------------
// Export

namespace
{
// Renders on a worker thread behind a progress window with a Cancel button.
class ExportJob final : public juce::ThreadWithProgressWindow
{
public:
    ExportJob (exporter::Pattern p, exporter::Options o, juce::File f, juce::Component* owner)
        : juce::ThreadWithProgressWindow ("Exporting...", true, true, 10000, {}, owner),
          pattern (std::move (p)), options (o), file (std::move (f))
    {
        setStatusMessage ("Rendering " + exporter::mixFileFor (file, options.format).getFileName());
    }

    void run() override
    {
        error = exporter::exportPattern (pattern, options, file, result, [this] (double fraction)
        {
            setProgress (fraction);
            return ! threadShouldExit();
        });
    }

    void threadComplete (bool userPressedCancel) override
    {
        if (userPressedCancel || result.cancelled)
        {
            // exportPattern removed the partial files.
        }
        else if (error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export failed", error);
        }
        else if (! result.files.isEmpty())
        {
            const auto mix = result.files.getFirst();
            juce::String text = "Saved " + mix.getFileName();
            if (result.files.size() > 1)
                text << " and " << (result.files.size() - 1) << (result.files.size() == 2 ? " stem" : " stems");
            text << " to " << mix.getParentDirectory().getFullPathName() << ".";

            if (result.clipped (options))
                text << "\n\nThe mix peaks at +" << juce::String (juce::Decibels::gainToDecibels (result.peak), 1)
                        << " dB, so it clips. Turn some tracks down, or export as 32-bit float WAV.";

            const auto box = juce::MessageBoxOptions()
                                 .withIconType (result.clipped (options) ? juce::MessageBoxIconType::WarningIcon
                                                                         : juce::MessageBoxIconType::InfoIcon)
                                 .withTitle ("Export finished")
                                 .withMessage (text)
                                 .withButton ("Show in Finder", 1)
                                 .withButton ("OK", 0);

            juce::AlertWindow::showAsync (box, [mix] (int choice)
            {
                if (choice == 1)
                    mix.revealToUser();
            });
        }

        delete this;
    }

private:
    exporter::Pattern pattern;
    exporter::Options options;
    juce::File file;
    exporter::Result result;
    juce::String error;
};
} // namespace

exporter::Pattern MainComponent::capturePattern() const
{
    exporter::Pattern p;
    p.bpm = transport.getBpm();

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        auto& t = p.tracks[(size_t) i];
        const auto& lane = *lanes[(size_t) i];

        t.sound = engine.getSound (i);
        t.volumeDb = lane.getVolumeDb();
        t.pan = lane.getPan();
        t.filterType = engine.getFilterType (i);
        t.filterCutoff = engine.getFilterCutoff (i);
        t.filterResonance = engine.getFilterResonance (i);
        t.crushBits = engine.getCrushBits (i);
        t.crushRate = engine.getCrushRate (i);
        t.reverbSend = engine.getReverbSend (i);
        t.delaySend = engine.getDelaySend (i);
        t.noteValue = lane.getNoteValue();
        t.numSteps = lane.getNumSteps();
        t.stepMask = lane.getStepMask();
        t.swing = lane.getSwing();
        t.muted = lane.isMuted();
        t.soloed = lane.isSoloed();
        t.name = project::displayTrackName (i, lane.getTrackName());
    }

    p.effects = engine.getSendFx();
    return p;
}

void MainComponent::openExport()
{
    if (exportWindow != nullptr)
    {
        exportWindow->toFront (true);
        return;
    }

    auto content = std::make_unique<ExportComponent> (settings.getExportOptions(), [this] { return capturePattern(); });
    content->onExport = [this] (const exporter::Options& options)
    {
        settings.setExportOptions (options);
        if (exportWindow != nullptr)
            exportWindow->exitModalState (0);
        chooseExportFile (options);
    };
    content->onCancel = [this]
    {
        if (exportWindow != nullptr)
            exportWindow->exitModalState (0);
    };
    content->setSize (ExportComponent::preferredWidth, ExportComponent::preferredHeight);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (content.release());
    options.dialogTitle = "Export Pattern";
    options.dialogBackgroundColour = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.componentToCentreAround = this;

    exportWindow = options.launchAsync();
}

void MainComponent::chooseExportFile (const exporter::Options& options)
{
    const auto folder = settings.getExportFolder();
    folder.createDirectory();

    const auto name = projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : juce::String ("Pattern");
    const auto ext = juce::String (exporter::extension (options.format));
    const auto suggested = folder.getChildFile (name + ext);

    fileChooser = std::make_unique<juce::FileChooser> ("Export pattern as " + ext.substring (1).toUpperCase(), suggested,
                                                       options.format == exporter::Format::aiff ? "*.aif;*.aiff" : "*.wav");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, options] (const juce::FileChooser& chooser)
                              {
                                  const auto chosen = chooser.getResult();
                                  if (chosen == juce::File())
                                      return;

                                  settings.setExportFolder (chosen.getParentDirectory());
                                  runExport (options, chosen);
                              });
}

void MainComponent::runExport (const exporter::Options& options, const juce::File& file)
{
    // The job deletes itself when it finishes.
    (new ExportJob (capturePattern(), options, file, this))->launchThread();
}
