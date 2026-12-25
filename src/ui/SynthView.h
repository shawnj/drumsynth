#pragma once

#include "AppSettings.h"
#include "engine/PatternExporter.h"
#include "session/SynthSession.h"
#include "ui/EffectsPanel.h"
#include "ui/LaneRow.h"
#include "ui/SoundEditor.h"
#include "ui/TransportBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

// The drum synth's window content, shared by the app and the plugin: transport
// bar, track tabs, sound editor, effects strip and the six drum-player lanes.
// It shows and edits a SynthSession, and has the project and export commands.
//
// In a plugin the host plays, sets the tempo and may automate the controls, so
// the view has no Play or BPM and keeps its controls up to date.
class SynthView final : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        private juce::Timer
{
public:
    enum class Mode
    {
        app,
        plugin
    };

    SynthView (SynthSession& session, AppSettings& settings, Mode mode);
    ~SynthView() override;

    static constexpr int defaultWidth = 1100, defaultHeight = 860;

    // The Settings button.
    std::function<void()> onSettings;
    // A project was opened, saved or closed (then the file is invalid).
    std::function<void (const juce::File& file)> onProjectChanged;

    // Opens the first .drumsynth project among files (command line / Finder "Open With").
    void openFiles (const juce::StringArray& files);

    // Opens a project file. Returns an error message, or empty on success.
    juce::String applyProject (const juce::File& file);

    // The app's keyboard shortcuts. Returns true if key was one.
    bool handleShortcut (const juce::KeyPress& key);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;
    // A dropped .drumsynth file opens that project.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;

    void selectTrack (int index);
    void previewTrack();
    // Showing the session
    void showSession();
    void showHostChanges();
    void showMix();
    void showSoloState();
    void showTrackName (int track);
    void showSoundName (int track);
    void updateWindowTitle();
    // Export
    void openExport();
    void chooseExportFile (const exporter::Options& options);
    void runExport (const exporter::Options& options, const juce::File& file);
    // Projects
    void showProjectMenu (juce::Component& button);
    void newProject();
    void startNewProject();
    void openProject();
    void openProjectFile (const juce::File& file);
    void saveProject (bool chooseLocation);
    void projectChanged();

    SynthSession& session;
    AppSettings& settings;
    const Mode mode;

    TransportBar transport;
    std::array<juce::TextButton, drumsynth::kNumTracks> trackTabs;
    SoundEditor soundEditor;
    EffectsPanel effectsPanel;
    std::array<std::unique_ptr<LaneRow>, drumsynth::kNumTracks> lanes;
    int selectedTrack = 0;
    int shownGeneration = -1;

    juce::Component::SafePointer<juce::DialogWindow> exportWindow;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::ThreadWithProgressWindow> exportJob;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthView)
};
