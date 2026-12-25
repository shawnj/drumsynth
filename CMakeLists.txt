cmake_minimum_required(VERSION 3.25)

# Apple silicon, macOS 13+. Must be set before project().
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures")
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")

project(DrumSynth VERSION 0.5.0 LANGUAGES C CXX)

# The version shown in the app. CI sets it to the release number (for example
# 0.5.3) so the app matches its GitHub Release; local builds use the one above.
# To start a new release series, change MAJOR.MINOR in project() above.
if(NOT DRUMSYNTH_VERSION)
    set(DRUMSYNTH_VERSION "${PROJECT_VERSION}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(DRUMSYNTH_BUILD_APP "Build the JUCE application" ON)
option(DRUMSYNTH_BUILD_TESTS "Build the engine unit tests" ON)

# ---------------------------------------------------------------------------
# Engine core: plain C++ with no JUCE dependency, so it is easy to unit test.
# ---------------------------------------------------------------------------
include(FetchContent)

add_library(drumsynth_core INTERFACE)
target_include_directories(drumsynth_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src/core)

if(DRUMSYNTH_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(NOT DRUMSYNTH_BUILD_APP)
    return()
endif()

# ---------------------------------------------------------------------------
# JUCE (AGPLv3). Pinned to a release tag; use -DJUCE_SOURCE_DIR=<path> to point
# at a local checkout instead of downloading.
# ---------------------------------------------------------------------------
set(JUCE_SOURCE_DIR "" CACHE PATH "Optional local JUCE checkout")
if(JUCE_SOURCE_DIR)
    add_subdirectory(${JUCE_SOURCE_DIR} ${CMAKE_BINARY_DIR}/juce EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

juce_add_gui_app(DrumSynth
    PRODUCT_NAME "DrumSynth"
    VERSION "${DRUMSYNTH_VERSION}"
    COMPANY_NAME "DrumSynth"
    BUNDLE_ID "io.github.shawnj.drumsynth"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/icon-1024.png"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

# Shared by the app and the plugin.
set(DRUMSYNTH_SHARED_SOURCES
    src/AppSettings.cpp
    src/engine/SynthEngine.cpp
    src/engine/PatternExporter.cpp
    src/project/Project.cpp
    src/session/SynthSession.cpp
    src/ui/EffectsPanel.cpp
    src/ui/ExportComponent.cpp
    src/ui/LaneRow.cpp
    src/ui/MidiMapEditor.cpp
    src/ui/SoundEditor.cpp
    src/ui/SynthView.cpp
    src/ui/TransportBar.cpp)

target_sources(DrumSynth PRIVATE
    ${DRUMSYNTH_SHARED_SOURCES}
    src/Main.cpp
    src/MainComponent.cpp
    src/ui/SettingsComponent.cpp)

target_include_directories(DrumSynth PRIVATE src)

target_compile_definitions(DrumSynth PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:DrumSynth,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:DrumSynth,JUCE_VERSION>")

target_link_libraries(DrumSynth
    PRIVATE
        drumsynth_core
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_audio_devices
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# VST3 plugin: the same drum synth as an instrument for a DAW.
#
# DAWs find the plugin in saved projects by the two codes below, so they must
# never change.
# ---------------------------------------------------------------------------
juce_add_plugin(DrumSynthPlugin
    PRODUCT_NAME "DrumSynth"
    VERSION "${DRUMSYNTH_VERSION}"
    COMPANY_NAME "DrumSynth"
    BUNDLE_ID "io.github.shawnj.drumsynth.plugin"
    PLUGIN_MANUFACTURER_CODE Shnj
    PLUGIN_CODE Drm6
    FORMATS VST3
    VST3_CATEGORIES Instrument Drum
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(DrumSynthPlugin PRIVATE
    ${DRUMSYNTH_SHARED_SOURCES}
    src/plugin/PluginEditor.cpp
    src/plugin/PluginProcessor.cpp)

target_include_directories(DrumSynthPlugin PRIVATE src)

target_compile_definitions(DrumSynthPlugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(DrumSynthPlugin
    PRIVATE
        drumsynth_core
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Tests that need JUCE (file formats, JSON) live here rather than in tests/.
# ---------------------------------------------------------------------------
if(DRUMSYNTH_BUILD_TESTS)
    juce_add_console_app(drumsynth_project_tests PRODUCT_NAME "drumsynth_project_tests")
    target_sources(drumsynth_project_tests PRIVATE
        tests/project_tests.cpp
        src/project/Project.cpp)
    target_include_directories(drumsynth_project_tests PRIVATE src)
    target_compile_definitions(drumsynth_project_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(drumsynth_project_tests
        PRIVATE
            drumsynth_core
            juce::juce_core
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    add_test(NAME project_tests COMMAND drumsynth_project_tests)
endif()

if(DRUMSYNTH_BUILD_TESTS)
    juce_add_console_app(drumsynth_export_tests PRODUCT_NAME "drumsynth_export_tests")
    target_sources(drumsynth_export_tests PRIVATE
        tests/export_tests.cpp
        src/engine/PatternExporter.cpp
        src/engine/SynthEngine.cpp)
    target_include_directories(drumsynth_export_tests PRIVATE src src/engine)
    target_compile_definitions(drumsynth_export_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(drumsynth_export_tests
        PRIVATE
            drumsynth_core
            juce::juce_audio_formats
            juce::juce_events
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    add_test(NAME export_tests COMMAND drumsynth_export_tests)
endif()

if(DRUMSYNTH_BUILD_TESTS)
    juce_add_console_app(drumsynth_session_tests PRODUCT_NAME "drumsynth_session_tests")
    target_sources(drumsynth_session_tests PRIVATE
        tests/session_tests.cpp
        src/engine/PatternExporter.cpp
        src/engine/SynthEngine.cpp
        src/project/Project.cpp
        src/session/SynthSession.cpp)
    target_include_directories(drumsynth_session_tests PRIVATE src src/engine)
    target_compile_definitions(drumsynth_session_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(drumsynth_session_tests
        PRIVATE
            drumsynth_core
            juce::juce_audio_formats
            juce::juce_events
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    add_test(NAME session_tests COMMAND drumsynth_session_tests)
endif()

if(DRUMSYNTH_BUILD_TESTS)
    juce_add_console_app(drumsynth_plugin_tests PRODUCT_NAME "drumsynth_plugin_tests")
    target_sources(drumsynth_plugin_tests PRIVATE
        tests/plugin_tests.cpp
        ${DRUMSYNTH_SHARED_SOURCES}
        src/plugin/PluginEditor.cpp
        src/plugin/PluginProcessor.cpp)
    target_include_directories(drumsynth_plugin_tests PRIVATE src src/engine)
    target_compile_definitions(drumsynth_plugin_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(drumsynth_plugin_tests
        PRIVATE
            drumsynth_core
            juce::juce_audio_utils
            juce::juce_audio_formats
            juce::juce_audio_processors
            juce::juce_gui_extra
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    add_test(NAME plugin_tests COMMAND drumsynth_plugin_tests)
endif()
