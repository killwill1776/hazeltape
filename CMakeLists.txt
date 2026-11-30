cmake_minimum_required(VERSION 3.22)

project(Hazeltape VERSION 0.7.2)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Apple Silicon + Intel in one binary; macOS 11+.
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    endif()
endif()

# Local builds reuse the PHANTOMWAVS JUCE copy (../DrumGirth/JUCE); CI downloads JUCE.
set(HZ_JUCE_DIR "" CACHE PATH "Local JUCE checkout (empty = download)")
if(HZ_JUCE_DIR AND EXISTS "${HZ_JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${HZ_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
else()
    include(FetchContent)
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.9
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

set(HZ_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND HZ_FORMATS AU)
endif()

juce_add_plugin(Hazeltape
    COMPANY_NAME                "PHANTOMWAVS"
    COMPANY_WEBSITE             "https://github.com/killwill1776/phantomwavs-releases"
    BUNDLE_ID                   "com.phantomwavs.hazeltape"
    PLUGIN_MANUFACTURER_CODE    Phwv
    PLUGIN_CODE                 Hztp
    PRODUCT_NAME                "Hazeltape"
    FORMATS                     ${HZ_FORMATS}
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    VST3_CATEGORIES             Instrument Sampler
    COPY_PLUGIN_AFTER_BUILD     FALSE
)

juce_add_binary_data(HazeltapeAssets SOURCES
    Resources/nebula.jpg
    Resources/PermanentMarker-Regular.ttf
    Resources/Rajdhani-SemiBold.ttf
    Resources/Rajdhani-Bold.ttf
    Resources/ShareTechMono-Regular.ttf
)

target_sources(Hazeltape PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/SamplerEngine.cpp
    Source/Skin.cpp
        Source/FxChain.cpp
        Source/PageFx.cpp
        Source/VoxLibrary.cpp
)

target_compile_definitions(Hazeltape PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(Hazeltape
    PRIVATE
        HazeltapeAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Headless DSP tests (no GUI): cmake -DHZ_TESTS=ON
option(HZ_TESTS "Build headless engine tests" OFF)
if(HZ_TESTS)
    juce_add_console_app(HazeltapeTests PRODUCT_NAME "HazeltapeTests")
    target_sources(HazeltapeTests PRIVATE tests/EngineTests.cpp Source/SamplerEngine.cpp Source/FxChain.cpp Source/PageFx.cpp Source/VoxLibrary.cpp)
    target_include_directories(HazeltapeTests PRIVATE Source)
    target_compile_definitions(HazeltapeTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(HazeltapeTests PRIVATE juce::juce_audio_formats juce::juce_audio_basics
                          PUBLIC juce::juce_recommended_config_flags)
endif()
