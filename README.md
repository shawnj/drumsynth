# DrumSynth

A 6-track drum synthesizer and step sequencer for Apple silicon Macs, as an app and as a VST3 plugin for your DAW. Built with C++20 and [JUCE](https://juce.com).

It started from [Sampler](https://github.com/shawnj/sampler) and keeps its app shell, step sequencer, mixer, MIDI input, project files and export. The difference is the sound source: instead of playing a WAV file, each track runs a drum synth engine with its own knobs.

![DrumSynth with a kick selected in the sound editor and a six-lane beat in the drum player](docs/screenshot.png)

## Features

- 6 tracks, each with one of 11 synth engines: Kick, Snare, Hi-hat, Tom, Clap, Cowbell, Rimshot, Clave, Shaker, FM perc or 808 sub. A new project starts as a kit: kick, snare, closed hat, open hat, tom and clap.
- A sound editor per track with the engine's knobs, a filter (low-pass, high-pass or band-pass with cutoff and resonance), a bitcrusher (bit depth and sample rate), sends to the shared reverb and delay, and a picture of one hit that follows playback
- A shared reverb (Room, Hall, Plate, Spring or Gated, with size, tone and level) and a tempo-synced delay (note length, feedback, tone, level) that every track can send to
- A drum player with one lane per track. Each lane has its own note value (1/4, 1/8 or 1/16), length (1 or 2 bars, or any step count from 1 to 32), swing, volume, pan, mute and solo.
- MIDI input: notes 36 to 41 (C1 to F1) trigger Tracks 1 to 6 by default, with velocity. You can change the mapping in Settings.
- Export the pattern to WAV or AIFF, with optional stems per track
- A VST3 instrument plugin that follows your DAW's tempo and transport, with automation and optional separate track outputs
- A Settings window for the audio output device, sample rate, buffer size and MIDI input devices

### Engines

| Engine | Knobs | How it makes its sound |
| --- | --- | --- |
| Kick | Tune, Decay, Sweep, Sweep time, Click, Drive | A sine wave whose pitch falls from Sweep semitones above Tune, plus a short noise click |
| Snare | Tune, Body, Snares, Tone, Snappy, Drive | Two sine tones for the drum body, plus filtered noise for the snare wires |
| Hi-hat | Tune, Decay, Tone, Metal, Ring | Six detuned square waves (the classic metallic hat) mixed with noise, through a band-pass and high-pass filter. Short Decay for a closed hat, long for an open hat. |
| Tom | Tune, Decay, Sweep, Sweep time, Noise, Drive | Like the kick, with a smaller pitch sweep and stick noise |
| Clap | Tone, Decay, Spread, Claps, Ring | Bursts of band-passed noise a few milliseconds apart, then a tail |
| Cowbell | Tune, Decay, Tone, Snap, Drive | Two square waves a fifth or so apart through a band-pass filter |
| Rimshot | Tune, Decay, Tone, Click, Drive | Two short sine rings far apart, a high-passed click, and drive for the crack |
| Clave | Tune, Decay, Click, Drive | One short, pure sine ring with a band of click on top |
| Shaker | Tone, Attack, Decay, Grain | Band-passed noise that swells and fades; Grain breaks it into separate beads |
| FM perc | Tune, Ratio, FM, Decay, FM decay, Drive | Two-operator FM. Whole-number ratios sound tonal (bells, toms), others metallic. The FM fades faster than the hit, so the tone gets purer as it rings. |
| 808 sub | Tune, Decay, Sweep, Sweep time, Drive, Tone | A long sine boom with a small pitch drop, driven then rounded off by a low-pass |

### Effects

- **Bitcrusher (per track):** **Bits** lowers the bit depth and **Rate** resamples the sound to a lower rate. Both are off at the top of their range (16 bits, 48 kHz). It comes before the track's filter.
- **Reverb and delay (shared):** each track has a **Reverb** and a **Delay** send knob in the sound editor. Sends are post-fader, so they follow the track's volume, pan and mute. The strip under the sound editor sets the shared reverb (Type, Size, Tone, Level) and delay (Time as a note length from 1/32 to 1/2, Feedback, Tone, Level). The delay follows the tempo.
- **Reverb types:** Room (small and tight), Hall (large and smooth; the reverb from v0.2), Plate (bright and dense), Spring (twangy, band-limited, with the chirp of a spring tank) and Gated (a big reverb cut off after a hold time, the 80s snare sound; Size sets how long the gate stays open). Projects saved before there was a choice open with Hall.

### Status

| Version | Scope | State |
| --- | --- | --- |
| v0.1 | App shell from Sampler, six synth engines, sound editor, sequencer, mixer, MIDI, projects, export, CI | Done |
| v0.2 | Rimshot, Clave, Shaker, FM perc and 808 sub engines; per-track bitcrusher; shared reverb and delay with per-track sends | Done |
| v0.3 | Reverb types: Room, Hall, Plate, Spring, Gated | Done |
| v0.4 | Swing knob on each lane | Done |
| v0.5 | VST3 plugin | Done |

Ideas for later versions:

- Choke groups, so a closed hat cuts an open hat
- Per-step accents and velocity
- Presets per engine, and a randomize button
- Knob changes that reach a hit while it is still ringing (today a change is heard from the next hit)

## Using it

- **Choose a sound:** select a track tab (or click a lane), pick an **Engine**, and turn its knobs. Hover over a knob to see its value; double-click it to go back to the default. **Reset** sets every knob of the engine back to its default.
- **Hear it:** click **Preview**, click the picture of the hit, or play the track's MIDI note (36 to 41 by default).
- **Program a beat:** click steps in a lane to turn them on, or drag across steps to paint several. Set each lane's note value (4ths, 8ths, 16ths) and length, then press **Play**. Lanes with different lengths cycle independently, so a 3-step lane against a 16-step lane gives a polyrhythm. **M** mutes a lane and **S** solos it.
- **Swing:** each lane has a **Swing** knob from 50% (straight) to 75%. It delays every second step at the lane's own note value, so a 16ths lane swings by sixteenths and an 8ths lane by eighths. 66% is a triplet feel. Lanes swing independently, so the hats can swing while the kick stays straight. Double-click the knob to go back to straight. Swing is saved in the project and applies to export. Projects saved before there was a knob open straight.
- **Mix:** each lane has volume and pan knobs. The filter, bitcrusher and reverb/delay sends are in the sound editor, and the shared reverb and delay are in the strip below it.
- **Rename a track:** double-click its name in the lane.
- **Projects:** use **Project** > New, Open, Save or Save As, or press Cmd+N, Cmd+O, Cmd+S or Cmd+Shift+S. A project is a single `Name.drumsynth` file (by default in `~/Music/DrumSynth/Projects`). Projects from v0.1 open as they were, with the new effects off; v0.1 cannot open projects saved by v0.2. It saves every track's engine and knobs, filter, bitcrusher, reverb and delay sends, the shared reverb and delay settings, lane patterns, note values, step counts, swing, volume, pan, mute, solo, names and BPM. The last project reopens when you start the app. You can also drop a `.drumsynth` file onto the window.
- **Export:** click **Export** to render the pattern (one full cycle of all lanes, or a set number of bars) to WAV or AIFF, with optional stems.
- **Play/Stop:** press Space.
- **Tempo:** change the BPM at any time; lanes stay in sync.

## Using the plugin

![The DrumSynth plugin, with Pattern on and the tempo from the DAW at the top right](docs/plugin-screenshot.png)

The plugin has the same tracks, engines, effects and lanes as the app. Add it to a MIDI or instrument track. These things differ:

- **Transport:** the lanes follow your DAW's play position, loop and tempo, so there is no Play or BPM. The delay follows the DAW's tempo too. Steps line up with the start of the song. Stopping the DAW stops the sound, including reverb and delay tails.
- **Pattern on/off:** turn the pattern off to play the tracks only from MIDI notes (36 to 41, C1 to F1, by default). MIDI notes also play while the pattern is on. Notes are one-shots, so their length does not matter.
- **Automation:** your DAW sees every track's mix, swing, engine knobs, filter, bitcrusher and sends as `T1 Volume`, `T1 Pan` and so on, plus the shared reverb and delay, and Pattern on/off. In Ableton Live, click **Configure** on the device and move a knob to add it.
- **Engine knobs in automation:** they are numbered by position, and their names follow the track's engine (`T1 Tune`, `T1 Decay`). If you change a track's engine, automation you already drew moves whatever knob is now in that position. The engine itself cannot be automated.
- **Separate outputs:** in the plugin's **Settings**, give a track its own output to process it on its own in your DAW. It then leaves the main mix, but its reverb and delay stay there, because all tracks share them. In Ableton Live, add an audio track and set **Audio From** to the DrumSynth track, then pick the output below it.
- **Saving:** everything is saved inside your DAW project. **Project** still opens and saves `.drumsynth` files, to swap work with the app.
- **Window size:** drag the bottom right corner.

## Install a build

Every merged pull request publishes a new GitHub Release with the DMG attached, so the easiest way to get the latest build is the **Releases** page of this repository: open the newest release and download `DrumSynth-<version>.dmg`.

Pull requests that are still open also build a DMG. To get one, open the run under **Actions** and download the **DrumSynth-macOS** artifact. GitHub delivers it as a zip file; unzip it to get the DMG.

The DMG holds the app, the plugin and a short install guide.

### The app

The app is not signed with an Apple Developer ID, so macOS blocks it the first time you open it. After you drag it to Applications, use either of these to open it:

- In Terminal, run `xattr -dr com.apple.quarantine /Applications/DrumSynth.app` once. This also fixes an "app is damaged" message.
- Or try to open the app once, then go to **System Settings > Privacy & Security** and click **Open Anyway** next to the message about DrumSynth.

### The VST3 plugin

1. Quit your DAW, then drag `DrumSynth.vst3` from the DMG into `~/Library/Audio/Plug-Ins/VST3`. In Finder, press Cmd+Shift+G to go there. If the folder does not exist, create it.
2. The plugin is not signed either, and **Open Anyway** is not reliable for plugins. In Terminal, run `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/DrumSynth.vst3`. Do this again after each update.
3. Open your DAW and rescan its plugins. In Ableton Live, turn on **Use VST3 Plug-In System Folders** under **Plug-Ins** in Live's settings.

The plugin needs a DAW that supports VST3 and runs natively on Apple silicon, not under Rosetta. Logic Pro and GarageBand do not support VST3.

### Releases and version numbers

Each merge to `main` gets the next tag in the form `vMAJOR.MINOR.N`:

- `MAJOR.MINOR` comes from `project(DrumSynth VERSION ...)` in `CMakeLists.txt` (currently `0.5`).
- `N` counts up by one with every merge: `v0.5.0`, `v0.5.1`, `v0.5.2`, and so on.
- To start a new series, change the version in `CMakeLists.txt` (for example to `0.6.0`). The next merge is then released as `v0.6.0`.
- The version of the app and the plugin (in Finder's Get Info) is set to the same number when CI builds it, so you never edit the version by hand for each pull request. Local builds show the version from `CMakeLists.txt`.

The release notes list the pull requests merged since the previous release. You can still release by hand by pushing a tag (for example `git tag v1.0.0 && git push --tags`); that release uses your tag as is.

## Build from source

You need macOS 13 or later on Apple silicon, Xcode 15 or later (or the Command Line Tools), and CMake 3.25 or later (`brew install cmake`).

```sh
git clone https://github.com/shawnj/drumsynth.git ~/repos/drumsynth
cd ~/repos/drumsynth

# Command-line build. The first configure downloads JUCE (about 1 minute).
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
open build/DrumSynth_artefacts/Release/DrumSynth.app
# The plugin is build/DrumSynthPlugin_artefacts/Release/VST3/DrumSynth.vst3

# Run the unit tests
ctest --test-dir build --output-on-failure
```

To debug in Xcode, generate an Xcode project instead:

```sh
cmake -S . -B build-xcode -G Xcode
open build-xcode/DrumSynth.xcodeproj
```

To use a local JUCE checkout instead of downloading one, add `-DJUCE_SOURCE_DIR=/path/to/JUCE` when you configure.

The engine core has no JUCE dependency, so its tests also build on their own: `cmake -S . -B build-core -DDRUMSYNTH_BUILD_APP=OFF && cmake --build build-core && ctest --test-dir build-core`.

## Project layout

```text
src/core/     Engine code with no JUCE dependency, unit tested: the drum synth engines
              (DrumSynth.h), sequencer timing, MIDI mapping, mixer, filter, pattern lengths
src/engine/   SynthEngine (the six tracks on the audio thread) and the pattern exporter
src/project/  Project save/load (.drumsynth files)
src/session/  One drum synth's state and playback, with no UI (the window shows and edits it)
src/plugin/   VST3 plugin: the processor, its automation parameters and its window
src/ui/       The window shared by the app and the plugin: transport bar, sound editor, lanes, Settings and Export windows
src/          App entry point, main window, persistent settings
tests/        Unit tests for src/core, export, engine, project, session and plugin tests
assets/icon/  App icon: icon.svg source, icon-1024.png (used by the build), DrumSynth.icns
docs/         Screenshots shown in this README, and the install guide that goes in the DMG
tools/        make_icon.py regenerates the icon PNG and .icns from icon.svg
.github/      CI: build, test, validate the plugin and package a DMG on macos-15; release it on merge
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for how to build, test and open a pull request. To report a security problem privately, see [SECURITY.md](SECURITY.md).

## License

This project is licensed under the GNU Affero General Public License v3, the same open-source license that JUCE is used under here. See [LICENSE](LICENSE).

The plugin uses Steinberg's VST 3 SDK, as included in JUCE, which is [MIT licensed](https://github.com/steinbergmedia/vst3sdk/blob/master/LICENSE.txt).
