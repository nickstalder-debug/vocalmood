cmake_minimum_required(VERSION 3.22)

project(VocalMood VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ------------------------------------------------------------------------------
# JUCE 8 Discovery (local installation preferred, FetchContent fallback)
# ------------------------------------------------------------------------------
set(JUCE_DIR "" CACHE PATH "Optional path to a local JUCE 8 source directory")
set(JUCE_GIT_TAG "8.0.13" CACHE STRING "JUCE 8 Git tag used when fetching via FetchContent")

if(JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(STATUS "VocalMood: Using local JUCE source at ${JUCE_DIR}")
    add_subdirectory("${JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    find_package(JUCE 8 CONFIG QUIET)
    if(JUCE_FOUND)
        message(STATUS "VocalMood: Using installed JUCE 8 CMake package")
    else()
        message(STATUS "VocalMood: JUCE 8 not found locally; fetching ${JUCE_GIT_TAG} via FetchContent")
        include(FetchContent)
        FetchContent_Declare(
            JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG        ${JUCE_GIT_TAG}
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(JUCE)
    endif()
endif()

if(APPLE)
    set(VM_PLUGIN_FORMATS VST3 AU Standalone)
else()
    set(VM_PLUGIN_FORMATS VST3 Standalone)
endif()

# ------------------------------------------------------------------------------
# Plugin Target: VocalMood (VST3 + AU on macOS + Standalone)
# ------------------------------------------------------------------------------
juce_add_plugin(VocalMood
    COMPANY_NAME                "VM Audio"
    COMPANY_WEBSITE             "https://example.com"
    COMPANY_EMAIL               "support@example.com"
    BUNDLE_ID                   "com.vmaudio.vocalmood"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     TRUE
    PLUGIN_MANUFACTURER_CODE    Vmod
    PLUGIN_CODE                 Vm01
    FORMATS                     ${VM_PLUGIN_FORMATS}
    PRODUCT_NAME                "VocalMood"
    VST3_CATEGORIES             "Fx" "Filter" "Distortion" "Reverb"
)

target_sources(VocalMood
    PRIVATE
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
        Source/CustomLookAndFeel.h
        Source/MoodVisualizer.h
        Source/PresetManager.h
        Source/VocalMoodDSP.h
)

target_include_directories(VocalMood
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/Source"
)

target_compile_definitions(VocalMood
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(VocalMood
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
