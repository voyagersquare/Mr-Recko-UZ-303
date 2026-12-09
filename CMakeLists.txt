cmake_minimum_required(VERSION 3.22)
project(MR_RECKO_UZ303 VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: link the C runtime statically so the .exe runs without the VC++ redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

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

juce_add_gui_app(MrReckoUZ303
    PRODUCT_NAME "Mr Recko UZ-303"
    COMPANY_NAME "Recko"
    BUNDLE_ID com.recko.uz303
    ICON_BIG Resources/icon.png
    ICON_SMALL Resources/icon.png
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "The unit samples from the audio input."
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

# LAME MP3 encoder (LGPL), built from the official 3.100 source release (song export to MP3)
include(FetchContent)
set(UZ_LAME_DIR "" CACHE PATH "Local LAME 3.100 source folder (otherwise it is downloaded)")
if(UZ_LAME_DIR)
    set(lame_SOURCE_DIR "${UZ_LAME_DIR}")
else()
    FetchContent_Declare(lame
        URL https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz
            https://deb.debian.org/debian/pool/main/l/lame/lame_3.100.orig.tar.gz
        URL_HASH SHA256=ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(lame)
endif()
set(UZ_LAME_SOURCES)
foreach(f bitstream encoder fft gain_analysis id3tag lame newmdct presets psymodel quantize quantize_pvt
          reservoir set_get tables takehiro util vbrquantize VbrTag version)
    list(APPEND UZ_LAME_SOURCES "${lame_SOURCE_DIR}/libmp3lame/${f}.c")
endforeach()
add_library(uz_lame STATIC ${UZ_LAME_SOURCES})
target_include_directories(uz_lame
    PUBLIC "${lame_SOURCE_DIR}/include"
    PRIVATE "${lame_SOURCE_DIR}/libmp3lame" "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/lame")
target_compile_definitions(uz_lame PRIVATE HAVE_CONFIG_H _CRT_SECURE_NO_WARNINGS)
set_target_properties(uz_lame PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(uz_lame PRIVATE /W0)
else()
    target_compile_options(uz_lame PRIVATE -w)
endif()

juce_add_binary_data(UZ303Assets
    SOURCES
        Resources/panel_off.png
        Resources/panel_on.png
        Resources/knob_strip.png
        Resources/layout.json)

target_sources(MrReckoUZ303
    PRIVATE
        Source/App/Main.cpp
        Source/App/MainComponent.cpp
        Source/App/MidiMapping.cpp
        Source/App/MidiSettingsWindow.cpp
        Source/App/SongExport.cpp
        Source/App/ArrangerWindow.cpp
        Source/App/SystemAudioCapture.cpp
        Source/UI/PanelComponent.cpp
        Source/UI/SevenSegment.cpp
        Source/Engine/Device.cpp
        Source/Engine/Effects.cpp
        Source/Engine/FactoryContent.cpp)

target_include_directories(MrReckoUZ303 PRIVATE Source)

target_compile_definitions(MrReckoUZ303
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_FLAC=1
        JUCE_DISPLAY_SPLASH_SCREEN=0
        UZ_VERSION_STRING="${PROJECT_VERSION}")

if(MSVC)
    target_compile_options(MrReckoUZ303 PRIVATE /bigobj)
endif()

# ASIO (Windows): point UZ_ASIO_SDK_DIR at the Steinberg ASIO SDK (the folder that holds
# common/iasiodrv.h). Without it the app still has Windows Audio (WASAPI) and DirectSound.
set(UZ_ASIO_SDK_DIR "" CACHE PATH "Steinberg ASIO SDK folder (contains common/iasiodrv.h)")
if(WIN32 AND UZ_ASIO_SDK_DIR)
    if(NOT EXISTS "${UZ_ASIO_SDK_DIR}/common/iasiodrv.h")
        message(FATAL_ERROR "UZ_ASIO_SDK_DIR does not contain common/iasiodrv.h: ${UZ_ASIO_SDK_DIR}")
    endif()
    target_include_directories(MrReckoUZ303 PRIVATE "${UZ_ASIO_SDK_DIR}/common")
    target_compile_definitions(MrReckoUZ303 PRIVATE JUCE_ASIO=1)
    message(STATUS "ASIO support: ON (${UZ_ASIO_SDK_DIR})")
else()
    message(STATUS "ASIO support: OFF")
endif()

target_link_libraries(MrReckoUZ303
    PRIVATE
        UZ303Assets
        uz_lame
        juce::juce_audio_utils
        juce::juce_audio_devices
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
        Source/App/MidiMapping.cpp
        Source/App/SongExport.cpp
        Source/Engine/Device.cpp
        Source/Engine/Effects.cpp
        Source/Engine/FactoryContent.cpp)
    target_include_directories(UZ303EngineTest PRIVATE Source)
    target_compile_definitions(UZ303EngineTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
    target_link_libraries(UZ303EngineTest PRIVATE uz_lame juce::juce_audio_basics juce::juce_audio_formats juce::juce_core juce::juce_data_structures
        PUBLIC juce::juce_recommended_config_flags)
endif()
