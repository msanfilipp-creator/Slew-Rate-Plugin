cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")

project(SlewRate VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SLEWRATE_COPY_PLUGIN "Copy the plug-ins into the system plug-in folders after building" OFF)
option(SLEWRATE_BUILD_TESTS "Build the DSP unit tests and the plug-in host test" ON)

# ---------------------------------------------------------------- JUCE
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.15
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

# ---------------------------------------------------------------- Plug-in
set(SLEWRATE_FORMATS VST3)
if(APPLE)
    list(APPEND SLEWRATE_FORMATS AU)
endif()

juce_add_plugin(SlewRate
    PRODUCT_NAME                "Slew Rate"
    COMPANY_NAME                "MSanfilipp Audio"
    BUNDLE_ID                   com.msanfilippaudio.slewrate
    PLUGIN_MANUFACTURER_CODE    Msan
    PLUGIN_CODE                 Slw1
    FORMATS                     ${SLEWRATE_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES             Fx Distortion
    AU_MAIN_TYPE                kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD     ${SLEWRATE_COPY_PLUGIN})

target_sources(SlewRate PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/GUI/CurveDisplay.cpp)

target_include_directories(SlewRate PRIVATE Source)

target_compile_definitions(SlewRate PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SlewRate
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------- Tests
if(SLEWRATE_BUILD_TESTS)
    enable_testing()

    # Pure C++ tests of the DSP curves (no JUCE).
    add_executable(SlewRateDSPTests Tests/DSPTests.cpp)
    target_include_directories(SlewRateDSPTests PRIVATE Source)
    add_test(NAME DSPTests COMMAND SlewRateDSPTests)

    # Loads the built VST3 like a host would and checks it end to end.
    juce_add_console_app(SlewRateHostTest PRODUCT_NAME "SlewRateHostTest")
    target_sources(SlewRateHostTest PRIVATE Tests/HostTest.cpp)
    target_compile_definitions(SlewRateHostTest PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(SlewRateHostTest
        PRIVATE
            juce::juce_audio_processors
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    add_dependencies(SlewRateHostTest SlewRate_VST3)

    # Renders the editor to a PNG (docs/screenshot.png) without a DAW.
    juce_add_console_app(SlewRateSnapshot PRODUCT_NAME "SlewRateSnapshot")
    target_sources(SlewRateSnapshot PRIVATE
        Tests/Snapshot.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/GUI/CurveDisplay.cpp)
    target_include_directories(SlewRateSnapshot PRIVATE Source)
    target_compile_definitions(SlewRateSnapshot PRIVATE
        JucePlugin_Name="Slew Rate"
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(SlewRateSnapshot
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)

    get_target_property(SLEWRATE_VST3_DIR SlewRate_VST3 LIBRARY_OUTPUT_DIRECTORY)
    add_test(NAME HostTest
             COMMAND SlewRateHostTest "${SLEWRATE_VST3_DIR}/Slew Rate.vst3")
endif()
