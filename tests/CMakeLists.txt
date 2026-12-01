# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later

add_executable(rmx_tests
    TestSignals.cpp
    AudioTests.cpp
    AnalysisTests.cpp
    StretchTests.cpp
    ProjectTests.cpp)
if(RMX_WITH_SEPARATION)
    target_sources(rmx_tests PRIVATE SeparationTests.cpp)
endif()
target_link_libraries(rmx_tests PRIVATE rmx::core Catch2::Catch2WithMain)
target_include_directories(rmx_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

include(Catch)
catch_discover_tests(rmx_tests WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
