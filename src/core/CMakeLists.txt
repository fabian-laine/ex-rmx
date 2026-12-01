# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# rmx_core: the audio engine. Its public headers (include/rmx) do not expose
# JUCE, so the engine can later sit behind any UI.

add_library(rmx_core STATIC
    src/Audio.cpp
    src/Analysis.cpp
    src/Stretch.cpp
    src/Project.cpp
    src/Renderer.cpp
    src/Player.cpp)
add_library(rmx::core ALIAS rmx_core)

target_include_directories(rmx_core PUBLIC include)
target_compile_features(rmx_core PUBLIC cxx_std_20)

target_link_libraries(rmx_core
    PRIVATE
        juce::juce_core
        juce::juce_events
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_devices
        juce::juce_dsp
        signalsmith-stretch
        juce::juce_recommended_config_flags)

# Clang LTO objects need lld or the gold plugin; GNU ld cannot link them.
if(NOT (CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    target_link_libraries(rmx_core PRIVATE juce::juce_recommended_lto_flags)
endif()

target_compile_definitions(rmx_core
    PRIVATE
        JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
        JUCE_STANDALONE_APPLICATION=1
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_FLAC=1
        JUCE_USE_OGGVORBIS=1
        JUCE_ALSA=${RMX_USE_ALSA}
        JUCE_JACK=${RMX_USE_JACK}
        JUCE_MODAL_LOOPS_PERMITTED=0
        RMX_HAVE_AUDIO_DEVICES=$<BOOL:${RMX_HAVE_AUDIO_DEVICES}>)

if(RMX_USE_ALSA)
    target_link_libraries(rmx_core PRIVATE PkgConfig::ALSA)
endif()
if(RMX_USE_JACK)
    target_include_directories(rmx_core PRIVATE ${JACK_INCLUDE_DIRS})
endif()

if(RMX_WITH_SEPARATION)
    target_sources(rmx_core PRIVATE src/Separation.cpp)
    target_link_libraries(rmx_core PRIVATE rmx_demucs)
    # Same SIMD flags as rmx_demucs: Eigen layouts must match across TUs.
    get_target_property(_demucs_opts rmx_demucs COMPILE_OPTIONS)
    set_source_files_properties(src/Separation.cpp PROPERTIES COMPILE_OPTIONS "${_demucs_opts}")
endif()

if(MSVC)
    target_compile_options(rmx_core PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(rmx_core PRIVATE -Wall -Wextra)
endif()
