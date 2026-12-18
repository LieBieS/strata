cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 12.0)
endif()

project(Strata VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
include(cmake/CompilerWarnings.cmake)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG e929d107f59a7d14d826236bbe66fcc4ee46fdc8
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Strata
    COMPANY_NAME "Strata Audio"
    BUNDLE_ID com.strataaudio.strata
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    PLUGIN_MANUFACTURER_CODE StAu
    PLUGIN_CODE Stra
    FORMATS VST3 Standalone
    PRODUCT_NAME "Strata"
)

juce_generate_juce_header(Strata)

target_sources(Strata
    PRIVATE
        source/PluginProcessor.cpp
        source/PluginEditor.cpp
        source/engine/AudioEngine.cpp
        source/engine/BandModel.cpp
        source/engine/PresetManager.cpp
        source/engine/ProcessorParameterLayout.cpp
        source/ui/StrataLookAndFeel.cpp
        source/ui/display/FrequencyEntryController.cpp
        source/ui/display/RubberBandSelectionController.cpp
        source/ui/display/SpectrumDisplayGeometry.cpp
        source/ui/display/SpectrumDisplayRenderer.cpp
        source/ui/display/SpectrumDisplayComponent.cpp
        source/ui/display/BandContextMenu.cpp
        source/ui/panels/MultiBandAdjustmentController.cpp
        source/ui/panels/ControlStripComponent.cpp
        source/ui/panels/BandControlPopupComponent.cpp
        source/ui/chrome/HeaderBarComponent.cpp
        source/ui/chrome/BottomBarComponent.cpp
        source/ui/chrome/ShortcutOverlayComponent.cpp
)

target_compile_definitions(Strata
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Strata
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

foreach(target IN ITEMS Strata Strata_VST3 Strata_Standalone)
    strata_enable_warnings(${target})
endforeach()

juce_add_console_app(strata-bench
    PRODUCT_NAME strata-bench
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
)

target_sources(strata-bench PRIVATE tests/perf/strata-bench.cpp)

target_link_libraries(strata-bench
    PRIVATE
        $<TARGET_FILE:Strata>
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

set_target_properties(strata-bench PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
)

add_dependencies(strata-bench Strata)
strata_enable_warnings(strata-bench)

juce_add_console_app(strata-tests
    PRODUCT_NAME strata-tests
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
)

target_sources(strata-tests PRIVATE
    tests/audio/strata-tests.cpp
    tests/audio/strata-ui-tests.cpp
)
target_include_directories(strata-tests PRIVATE
    source
    "${CMAKE_CURRENT_BINARY_DIR}/Strata_artefacts/JuceLibraryCode"
)

target_link_libraries(strata-tests
    PRIVATE
        $<TARGET_FILE:Strata>
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

set_target_properties(strata-tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
)

add_dependencies(strata-tests Strata)
strata_enable_warnings(strata-tests)

juce_add_console_app(strata-dsp-measurements
    PRODUCT_NAME strata-dsp-measurements
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
)

target_sources(strata-dsp-measurements PRIVATE tests/audio/strata-dsp-measurements.cpp)
target_include_directories(strata-dsp-measurements PRIVATE source tests/audio)

target_link_libraries(strata-dsp-measurements
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

set_target_properties(strata-dsp-measurements PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
)

strata_enable_warnings(strata-dsp-measurements)

juce_add_console_app(strata-render
    PRODUCT_NAME strata-render
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
)

target_sources(strata-render PRIVATE tests/ui/strata-render.cpp)
target_include_directories(strata-render PRIVATE source)

target_link_libraries(strata-render
    PRIVATE
        $<TARGET_FILE:Strata>
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

set_target_properties(strata-render PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
)

add_dependencies(strata-render Strata)
strata_enable_warnings(strata-render)
