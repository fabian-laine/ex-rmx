# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later

add_executable(rmx main.cpp)
target_link_libraries(rmx PRIVATE rmx::core)
target_compile_definitions(rmx PRIVATE RMX_WITH_SEPARATION=$<BOOL:${RMX_WITH_SEPARATION}>)
if(MSVC)
    target_compile_options(rmx PRIVATE /W4 /utf-8)
else()
    target_compile_options(rmx PRIVATE -Wall -Wextra)
endif()
install(TARGETS rmx RUNTIME DESTINATION bin)
