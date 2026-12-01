# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later

cmake_minimum_required(VERSION 3.24)

project(ex-rmx
    VERSION 0.0.1
    DESCRIPTION "Free and open source remix studio for electronic music"
    HOMEPAGE_URL "https://github.com/fabian-laine/ex-rmx"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(RMX_BUILD_TESTS "Build the unit tests" ON)
option(RMX_BUILD_CLI "Build the rmx command line tool" ON)
option(RMX_WITH_SEPARATION "Build stem separation (demucs.cpp)" ON)
set(RMX_AUDIO_DEVICES "AUTO" CACHE STRING "Real-time audio output: AUTO, ON or OFF")
set_property(CACHE RMX_AUDIO_DEVICES PROPERTY STRINGS AUTO ON OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(RmxDependencies)

add_subdirectory(src/core)
if(RMX_BUILD_CLI)
    add_subdirectory(src/cli)
endif()

if(RMX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
