#include "SynthView.h"

#include "ui/ExportComponent.h"

namespace
{
juce::File projectsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("DrumSynth").getChildFile ("Projects");
}
} // namespace

SynthView::SynthView (SynthSession& s, AppSettings& a, Mode m)
    : session (s), settings (a), mode (m), transport (m == Mode::plugin), soundEditor (s.engine)
{
    // Transport
    transport.onSettings = [this] { if (onSettings) onSettings(); };
    transport.onExport = [this] { openExport(); };
    transport.onProject = [this] (juce::Component& button) { showProjectMenu (button); };
    transport.onPlayStateChanged = [this] (bool shouldPlay) { session.setPlaying (shouldPlay); };
    transport.onPatternChanged = [this] (bool on) { session.sequencer.setPatternOn (on); };
    transport.onBpmChanged = [this] (double bpm) { session.setBpm (bpm); };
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
    soundEditor.onEngineChanged = [this] (int track) { showSoundName (track); };
    addAndMakeVisible (soundEditor);

    effectsPanel.onChange = [this] (const drumsynth::SendFxSettings& before, const drumsynth::SendFxSettings& after)
    {
        session.engine.changeSendFx (before, after);
    };
    addAndMakeVisible (effectsPanel);

    // Drum-player lanes
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        lanes[(size_t) i] = std::make_unique<LaneRow> (i);
        auto& lane = *lanes[(size_t) i];
        lane.onSelect = [this] (int index) { selectTrack (index); };
        lane.onPatternChanged = [this, &lane] (int index)
        {
            session.setPattern (index, lane.getNoteValue(), lane.getNumSteps(), lane.getStepMask());
        };
        lane.onMuteChanged = [this] (int index, bool muted) { session.setMuted (index, muted); };
        lane.onSoloChanged = [this] (int index, bool soloed)
        {
            session.setSoloed (index, soloed);
            showSoloState();
        };
        lane.onVolumeChanged = [this] (int index, float volumeDb) { session.engine.setVolumeDb (index, volumeDb); };
        lane.onPanChanged = [this] (int index, float pan) { session.engine.setPan (index, pan); };
        lane.onSwingChanged = [this] (int index, double swing) { session.sequencer.setSwing (index, swing); };
        lane.onNameChanged = [this] (int index, const juce::String& name)
        {
            session.setTrackName (index, name);
            showTrackName (index);
        };
        addAndMakeVisible (lane);
    }

    showSession();
    setSize (defaultWidth, defaultHeight);
    startTimerHz (30);
}

SynthView::~SynthView()
{
    stopTimer();

    if (exportWindow != nullptr)
        delete exportWindow.getComponent();
}

void SynthView::timerCallback()
{
    // Something other than this window replaced the session, such as a host
    // restoring a plugin.
    if (session.getGeneration() != shownGeneration)
        showSession();

    if (mode == Mode::plugin)
        showHostChanges();

    transport.setOutputLevel (session.takeOutputPeak());
    soundEditor.setOutputSampleRate (session.engine.getOutputRate());
    soundEditor.updatePlayPosition();

    const auto hits = session.takeNoteHits();
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        if ((hits & (1u << (unsigned) i)) != 0)
            lanes[(size_t) i]->flash();

    // Each lane counts its own steps against the shared beat clock.
    const bool showPlayhead = session.sequencer.isPlaying() && session.sequencer.isPatternOn();
    const auto beats = session.sequencer.getBeatPosition();

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        lanes[(size_t) i]->setPlayheadStep (showPlayhead ? session.sequencer.stepAt (i, beats) : -1);
}

// A host changes the tempo, and automates the mix, sounds and effects.
void SynthView::showHostChanges()
{
    transport.setHostTempo (session.getBpm());
    transport.setPatternOn (session.sequencer.isPatternOn());
    showMix();
    soundEditor.showHostChanges();
    effectsPanel.setSettings (session.engine.getSendFx());
}

void SynthView::showMix()
{
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        lanes[(size_t) i]->setMix (session.isMuted (i), session.isSoloed (i), session.engine.getVolumeDb (i),
                                   session.engine.getPan (i), session.sequencer.getSwing (i));
    showSoloState();
}

void SynthView::selectTrack (int index)
{
    selectedTrack = index;
    trackTabs[(size_t) index].setToggleState (true, juce::dontSendNotification);
    soundEditor.setTrackIndex (index);
    soundEditor.setTrackName (session.getDisplayName (index));

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        lanes[(size_t) i]->setSelected (i == index);
}

void SynthView::showTrackName (int track)
{
    const auto display = session.getDisplayName (track);
    trackTabs[(size_t) track].setButtonText (display);
    trackTabs[(size_t) track].setTooltip (display + " (double-click its name in the lane to rename)");
    if (track == selectedTrack)
        soundEditor.setTrackName (display);
}

void SynthView::showSoundName (int track)
{
    lanes[(size_t) track]->setSoundName (drumsynth::engineSpec (session.engine.getEngine (track)).name);
}

void SynthView::previewTrack()
{
    session.engine.trigger (selectedTrack, 1.0f);
}

// ---------------------------------------------------------------------------
// Projects

void SynthView::showProjectMenu (juce::Component& button)
{
    juce::PopupMenu menu;
    menu.addItem ("New Project", [this] { newProject(); });
    menu.addItem ("Open Project...", [this] { openProject(); });
    menu.addSeparator();
    menu.addItem ("Save Project", [this] { saveProject (false); });
    menu.addItem ("Save Project As...", [this] { saveProject (true); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button).withDeletionCheck (*this));
}

bool SynthView::handleShortcut (const juce::KeyPress& key)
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

void SynthView::parentHierarchyChanged()
{
    updateWindowTitle();
}

// Remembered by whoever owns this view.
void SynthView::projectChanged()
{
    if (onProjectChanged)
        onProjectChanged (session.getProjectFile());
    updateWindowTitle();
}

void SynthView::updateWindowTitle()
{
    if (mode == Mode::plugin)
        return; // the window belongs to the host

    const auto projectFile = session.getProjectFile();
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName (projectFile == juce::File()
                             ? juce::String ("DrumSynth")
                             : projectFile.getFileNameWithoutExtension() + " - DrumSynth");
}

// Dims the lanes that a solo on another lane leaves silent.
void SynthView::showSoloState()
{
    for (int i = 0; i < drumsynth::kNumTracks; ++i)
        lanes[(size_t) i]->setSilencedBySolo (session.isSilencedBySolo (i));
}

// Updates every control from the session, after it changed as a whole.
void SynthView::showSession()
{
    shownGeneration = session.getGeneration();

    for (int i = 0; i < drumsynth::kNumTracks; ++i)
    {
        const auto state = session.getLane (i);
        auto& lane = *lanes[(size_t) i];
        lane.setPattern (state.noteValue, state.numSteps, state.stepMask);
        lane.setTrackName (state.name);
        showTrackName (i);
        showSoundName (i);
    }

    showMix();
    effectsPanel.setSettings (session.engine.getSendFx());
    transport.setBpm (session.getBpm());
    transport.setPlaying (session.sequencer.isPlaying());
    selectTrack (0);
    updateWindowTitle();
}

void SynthView::startNewProject()
{
    session.reset();
    showSession();
    projectChanged();
}

void SynthView::newProject()
{
    if (! session.hasContent())
    {
        startNewProject();
        return;
    }

    const auto options = juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::QuestionIcon)
                             .withTitle ("New project")
                             .withMessage ("Start again from the default kit with empty patterns? Anything not saved will be lost.")
                             .withButton ("Clear", 1)
                             .withButton ("Cancel", 0)
                             .withAssociatedComponent (this);

    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<SynthView> (this)] (int result)
    {
        if (result == 1 && safe != nullptr)
            safe->startNewProject();
    });
}

juce::String SynthView::applyProject (const juce::File& file)
{
    ProjectState state;
    if (const auto error = project::load (file, state); error.isNotEmpty())
        return error;

    session.apply (state);
    session.setProjectFile (file);
    showSession();
    projectChanged();
    return {};
}

void SynthView::openProjectFile (const juce::File& file)
{
    if (const auto error = applyProject (file); error.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not open project", error, {}, this);
}

void SynthView::openProject()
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

void SynthView::saveProject (bool chooseLocation)
{
    auto writeTo = [this] (const juce::File& file)
    {
        if (const auto error = project::save (session.capture(), file); error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not save project",
                                                    error, {}, this);
            return;
        }

        session.setProjectFile (file);
        projectChanged();
    };

    const auto projectFile = session.getProjectFile();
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

void SynthView::openFiles (const juce::StringArray& files)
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

bool SynthView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension (project::extension))
            return true;
    return false;
}

void SynthView::filesDropped (const juce::StringArray& files, int, int)
{
    openFiles (files);
}

// ---------------------------------------------------------------------------
// Layout

void SynthView::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void SynthView::resized()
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
class ExportJobThread final : public juce::ThreadWithProgressWindow
{
public:
    ExportJobThread (exporter::Pattern p, exporter::Options o, juce::File f, juce::Component* owner)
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

        if (onFinished)
            onFinished(); // may delete this
    }

    std::function<void()> onFinished;

private:
    exporter::Pattern pattern;
    exporter::Options options;
    juce::File file;
    exporter::Result result;
    juce::String error;
};
} // namespace

void SynthView::openExport()
{
    if (exportWindow != nullptr)
    {
        exportWindow->toFront (true);
        return;
    }

    auto content = std::make_unique<ExportComponent> (settings.getExportOptions(), [this] { return session.capturePattern(); });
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

void SynthView::chooseExportFile (const exporter::Options& options)
{
    const auto folder = settings.getExportFolder();
    folder.createDirectory();

    const auto projectFile = session.getProjectFile();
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

void SynthView::runExport (const exporter::Options& options, const juce::File& file)
{
    // Owned here, so closing the window cancels an export that is still running.
    auto job = std::make_unique<ExportJobThread> (session.capturePattern(), options, file, this);
    job->onFinished = [this] { exportJob.reset(); };
    exportJob = std::move (job);
    exportJob->launchThread();
}
