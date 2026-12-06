cmake_minimum_required(VERSION 3.22)
project(MR_RECKO_UZ303 VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: pass -DJUCE_DIR=/path/to/JUCE to use a local checkout, otherwise it is downloaded.
if(DEFINED JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(UZ_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND UZ_FORMATS AU)
endif()

juce_add_plugin(MrReckoUZ303
    COMPANY_NAME "Recko"
    PLUGIN_MANUFACTURER_CODE Rcko
    PLUGIN_CODE Uz33
    FORMATS ${UZ_FORMATS}
    PRODUCT_NAME "Mr Recko UZ-303"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Sampler
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

juce_add_binary_data(UZ303Assets
    SOURCES
        Resources/panel_off.png
        Resources/panel_on.png
        Resources/knob_strip.png
        Resources/layout.json)

target_sources(MrReckoUZ303
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/UI/SevenSegment.cpp
        Source/Engine/Device.cpp
        Source/Engine/Effects.cpp
        Source/Engine/FactoryContent.cpp)

target_include_directories(MrReckoUZ303 PRIVATE Source)

target_compile_definitions(MrReckoUZ303
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(MrReckoUZ303
    PRIVATE
        UZ303Assets
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# headless engine test (no GUI)
option(UZ_BUILD_TESTS "Build the engine test" ON)
if(UZ_BUILD_TESTS)
    juce_add_console_app(UZ303EngineTest PRODUCT_NAME "UZ303EngineTest")
    target_sources(UZ303EngineTest PRIVATE
        Tests/EngineTest.cpp
        Source/Engine/Device.cpp
        Source/Engine/Effects.cpp
        Source/Engine/FactoryContent.cpp)
    target_include_directories(UZ303EngineTest PRIVATE Source)
    target_compile_definitions(UZ303EngineTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(UZ303EngineTest PRIVATE juce::juce_audio_basics juce::juce_audio_formats juce::juce_core juce::juce_data_structures
        PUBLIC juce::juce_recommended_config_flags)
endif()
