# Contributing to DrumSynth

Thanks for your interest in DrumSynth. Bug reports, ideas and pull requests are welcome.

## Reporting bugs and asking for features

Open an issue with what you did, what you expected and what happened instead. Include your macOS version and the DrumSynth version (or commit). A `.drumsynth` project file that shows the problem helps a lot.

For a security problem, do not open an issue. Follow [SECURITY.md](SECURITY.md) instead.

## Building

You need macOS 13 or later on Apple silicon, Xcode 15 or later (or the Command Line Tools), and CMake 3.25 or later (`brew install cmake`).

```sh
git clone https://github.com/shawnj/drumsynth.git
cd drumsynth

# The first configure downloads JUCE (about 1 minute).
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
open build/DrumSynth_artefacts/Release/DrumSynth.app
```

To debug in Xcode, generate an Xcode project instead:

```sh
cmake -S . -B build-xcode -G Xcode
open build-xcode/DrumSynth.xcodeproj
```

To use a local JUCE checkout instead of downloading one, add `-DJUCE_SOURCE_DIR=/path/to/JUCE` when you configure.

The app and its tests also build on Linux, which is handy for checking a change without a Mac. On Debian or Ubuntu, install the JUCE dependencies first:

```sh
sudo apt install libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxi-dev libgl-dev
```

Only the macOS build is released and supported.

## Running the tests

```sh
ctest --test-dir build --output-on-failure
```

The engine core in `src/core/` has no JUCE dependency, so its tests also build on their own, which is much faster:

```sh
cmake -S . -B build-core -DDRUMSYNTH_BUILD_APP=OFF
cmake --build build-core
ctest --test-dir build-core
```

Please add or update tests in `tests/` when you change code in `src/core/`, the exporter or project save/load.

## Pull requests

1. Fork the repository and create a branch from `main`.
2. Keep each pull request to one change, and describe what it does and how you tested it.
3. Make sure the project builds and all tests pass.
4. Open the pull request against `main`.

Every pull request runs the CI build on macOS, which builds the app and the VST3 plugin, runs the tests, checks the plugin with pluginval and packages a DMG. A pull request needs a passing build and a review before it is merged. Nothing is pushed to `main` directly.

If you change the project file format, keep older projects loading: add a default for any new key, and mention the change in the README.

## Code style

- Never rename or reorder the plugin's parameters (`src/plugin/`), or change its codes in `CMakeLists.txt`: DAW projects refer to them.
- C++20, following the style of the surrounding code (4-space indents, JUCE-style spacing).
- Code in `src/core/` must not depend on JUCE and must be safe to call on the audio thread: no allocation, locks or I/O while processing audio.
- No emoji in Markdown files.

## License

DrumSynth is licensed under the GNU Affero General Public License v3 (see [LICENSE](LICENSE)). By submitting a pull request, you agree that your contribution is licensed under the same terms.
