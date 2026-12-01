# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Third-party dependencies, pinned by version and SHA-256.
# Every dependency must be AGPL-3.0-compatible (see docs/licensing.md).

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# --- JUCE 9 (AGPL-3.0) -------------------------------------------------------
FetchContent_Declare(juce
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/9.0.6.tar.gz
    URL_HASH SHA256=103e6c9d5f17f19bc7b5485a890573609d326513aad4db6b045181f4936ef424
    DOWNLOAD_EXTRACT_TIMESTAMP ON)

# --- Signalsmith Stretch (MIT) and its FFT dependency ------------------------
FetchContent_Declare(signalsmith-linear
    URL https://github.com/Signalsmith-Audio/linear/archive/refs/tags/0.6.4.tar.gz
    URL_HASH SHA256=2cb10d84b96c626255ab46c4aa4c80f64ae532be487063cff6a08903c1445a56
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
FetchContent_Declare(signalsmith-stretch
    URL https://github.com/signalsmith-audio/signalsmith-stretch/archive/refs/tags/1.4.0.tar.gz
    URL_HASH SHA256=077235709ecf2a358545e3ca7bdf32859f70f5c9afb4493e078bd753c9aff284
    DOWNLOAD_EXTRACT_TIMESTAMP ON)

FetchContent_MakeAvailable(juce signalsmith-linear signalsmith-stretch)

# --- Catch2 (BSL-1.0), tests only --------------------------------------------
if(RMX_BUILD_TESTS)
    FetchContent_Declare(catch2
        URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
        URL_HASH SHA256=d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d
        DOWNLOAD_EXTRACT_TIMESTAMP ON)
    FetchContent_MakeAvailable(catch2)
endif()

# --- Real-time audio backends ------------------------------------------------
set(RMX_HAVE_AUDIO_DEVICES OFF)
set(RMX_USE_ALSA 0)
set(RMX_USE_JACK 0)

if(RMX_AUDIO_DEVICES STREQUAL "OFF")
    message(STATUS "ex-rmx: real-time audio disabled")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig)
    if(PkgConfig_FOUND)
        pkg_check_modules(ALSA IMPORTED_TARGET alsa)
        pkg_check_modules(JACK IMPORTED_TARGET jack)
    endif()
    if(ALSA_FOUND)
        set(RMX_USE_ALSA 1)
    endif()
    if(JACK_FOUND)
        # Also covers PipeWire through pipewire-jack.
        set(RMX_USE_JACK 1)
    endif()
    if(RMX_USE_ALSA OR RMX_USE_JACK)
        set(RMX_HAVE_AUDIO_DEVICES ON)
    elseif(RMX_AUDIO_DEVICES STREQUAL "ON")
        message(FATAL_ERROR "ex-rmx: no audio backend found. Install alsa-lib-devel and/or "
                            "pipewire-jack-audio-connection-kit-devel (Fedora).")
    else()
        message(WARNING "ex-rmx: no ALSA/JACK headers found, building without real-time playback. "
                        "Fedora: sudo dnf install alsa-lib-devel pipewire-jack-audio-connection-kit-devel")
    endif()
else()
    # CoreAudio (macOS) and WASAPI (Windows) ship with the OS.
    set(RMX_HAVE_AUDIO_DEVICES ON)
endif()
message(STATUS "ex-rmx: real-time audio=${RMX_HAVE_AUDIO_DEVICES} (ALSA=${RMX_USE_ALSA}, JACK=${RMX_USE_JACK})")

# --- Stem separation: demucs.cpp (MIT) + Eigen (MPL-2.0) ----------------------
# Only the inference code is fetched. No model weights are downloaded or
# bundled: see docs/separation.md for why.
if(RMX_WITH_SEPARATION)
    FetchContent_Declare(demucscpp
        URL https://github.com/sevagh/demucs.cpp/archive/4edae497a114de1ccb17ac9b4a2b8fc0144714d7.tar.gz
        URL_HASH SHA256=93dcefc32a7993224edcfea9b36e98a793bd90e730a3ed9a21da12b678676eef
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        SOURCE_SUBDIR do-not-add-subdirectory)
    FetchContent_Declare(eigen_demucs
        URL https://gitlab.com/libeigen/eigen/-/archive/dd8c71e62852b2fe429edb6682ac91fd1c578a26/eigen-dd8c71e62852b2fe429edb6682ac91fd1c578a26.tar.gz
        URL_HASH SHA256=e8cbc003b1fa5e0d0d142c58155aaf341f87783d213d31a605a19b2f13d27acc
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        SOURCE_SUBDIR do-not-add-subdirectory)
    FetchContent_MakeAvailable(demucscpp eigen_demucs)

    set(_dm ${demucscpp_SOURCE_DIR}/src)
    add_library(rmx_demucs STATIC
        ${_dm}/crosstransformer.cpp ${_dm}/dsp.cpp ${_dm}/encdec.cpp ${_dm}/layers.cpp
        ${_dm}/lstm.cpp ${_dm}/model_apply.cpp ${_dm}/model_inference.cpp ${_dm}/model_load.cpp)
    target_include_directories(rmx_demucs PUBLIC ${_dm})
    target_include_directories(rmx_demucs SYSTEM PUBLIC ${eigen_demucs_SOURCE_DIR})
    target_compile_features(rmx_demucs PUBLIC cxx_std_17)
    if(MSVC)
        target_compile_options(rmx_demucs PRIVATE /O2 /fp:fast /W0 /utf-8
            $<$<STREQUAL:${CMAKE_SYSTEM_PROCESSOR},AMD64>:/arch:AVX2>)
    else()
        target_compile_options(rmx_demucs PRIVATE -O3 -ffp-contract=fast -fno-math-errno -fno-trapping-math -freciprocal-math -fno-signed-zeros -fassociative-math -w)
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
            target_compile_options(rmx_demucs PRIVATE -march=x86-64-v3)
        endif()
    endif()
    find_package(OpenMP COMPONENTS CXX)
    if(OpenMP_CXX_FOUND)
        target_link_libraries(rmx_demucs PRIVATE OpenMP::OpenMP_CXX)
    endif()
endif()
