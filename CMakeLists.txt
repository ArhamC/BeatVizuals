cmake_minimum_required(VERSION 3.22)
project(BeatViz VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Pull JUCE straight from GitHub at a pinned release (cached in build/_deps).
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(BeatViz
    COMPANY_NAME                BeatViz
    PRODUCT_NAME                "BeatViz"
    PLUGIN_MANUFACTURER_CODE    Btvz
    PLUGIN_CODE                 Bvz1
    FORMATS                     VST3 Standalone
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    VST3_CATEGORIES             Fx Analyzer
    # Copying into C:\Program Files\Common Files\VST3 needs admin, so it's off;
    # see README for where to put the built .vst3.
    COPY_PLUGIN_AFTER_BUILD     FALSE
)

target_sources(BeatViz PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/SpectrumAnalyzer.cpp
    Source/VisualEngine.cpp
    Source/Look.cpp
    Source/SceneRenderer.cpp
    Source/VideoExporter.cpp
    Source/FlpTimeline.cpp
)

target_compile_definitions(BeatViz PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(BeatViz
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Command-line check of the .flp reader: prints the lanes BeatViz would build.
juce_add_console_app(flp_dump PRODUCT_NAME "flp_dump")
target_sources(flp_dump PRIVATE Tools/flp_dump.cpp Source/FlpTimeline.cpp)
target_compile_definitions(flp_dump PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(flp_dump PRIVATE juce::juce_core PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
