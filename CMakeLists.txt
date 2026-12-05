cmake_minimum_required(VERSION 3.13)
project(ChessNXOffline LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 QUIET IMPORTED_TARGET sdl2)
if(NOT SDL2_FOUND)
    pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2-compat)
endif()
pkg_check_modules(SDL2_IMAGE REQUIRED IMPORTED_TARGET SDL2_image)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)

if(CMAKE_CXX_COMPILER MATCHES "/ucrt64/bin/")
    foreach(PKG_TARGET PkgConfig::SDL2 PkgConfig::SDL2_IMAGE PkgConfig::CURL)
        get_target_property(PKG_INCLUDE_DIRS ${PKG_TARGET} INTERFACE_INCLUDE_DIRECTORIES)
        # GCC already searches UCRT; adding this path early breaks libstdc++ include_next.
        foreach(PKG_INCLUDE_DIR IN LISTS PKG_INCLUDE_DIRS)
            if(PKG_INCLUDE_DIR MATCHES "/ucrt64/include$")
                list(REMOVE_ITEM PKG_INCLUDE_DIRS "${PKG_INCLUDE_DIR}")
            endif()
        endforeach()
        set_property(TARGET ${PKG_TARGET} PROPERTY
            INTERFACE_INCLUDE_DIRECTORIES "${PKG_INCLUDE_DIRS}")
    endforeach()
endif()

add_library(chess_core
    src/chess.cpp
    src/ai.cpp
)
target_include_directories(chess_core PUBLIC src)

add_library(chess_frontend
    src/input.cpp
    src/ui.cpp
    src/audio.cpp
    src/texture_packs.cpp
    src/lichess_json.cpp
    src/lichess_client.cpp
)
target_include_directories(chess_frontend PUBLIC src)
target_link_libraries(chess_frontend PUBLIC
    PkgConfig::SDL2
    PkgConfig::SDL2_IMAGE
    PkgConfig::CURL
)
if(WIN32 OR MINGW OR CMAKE_CXX_COMPILER MATCHES "mingw|ucrt64")
    target_link_libraries(chess_frontend PUBLIC ws2_32 bcrypt)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch")
    target_link_directories(chess_frontend PUBLIC ${SDL2_IMAGE_STATIC_LIBRARY_DIRS})
    target_link_libraries(chess_frontend PUBLIC ${SDL2_IMAGE_STATIC_LIBRARIES})
endif()

add_executable(chess-nx src/main.cpp)
target_link_libraries(chess-nx PRIVATE chess_core chess_frontend)

file(GLOB_RECURSE CHESS_ASSETS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/*"
)

if(CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch")
    target_compile_definitions(chess_frontend PRIVATE CHESS_NX_SWITCH=1)
    target_compile_definitions(chess-nx PRIVATE CHESS_NX_SWITCH=1)
    target_link_libraries(chess-nx PRIVATE nx)

    find_program(NACPTOOL nacptool
        HINTS "$ENV{DEVKITPRO}/tools/bin" "C:/devkitPro/tools/bin")
    find_program(ELF2NRO elf2nro
        HINTS "$ENV{DEVKITPRO}/tools/bin" "C:/devkitPro/tools/bin")
    if(NOT NACPTOOL OR NOT ELF2NRO)
        message(FATAL_ERROR "devkitPro nacptool and elf2nro are required for an NRO build")
    endif()

    set(CHESS_ROMFS "${CMAKE_CURRENT_BINARY_DIR}/romfs")
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/assets" DESTINATION "${CHESS_ROMFS}")
    set(CHESS_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg")
    if(NOT EXISTS "${CHESS_ICON}")
        message(FATAL_ERROR "The Sphaira-compatible Switch application icon is required: ${CHESS_ICON}")
    endif()
    set(CHESS_NACP "${CMAKE_CURRENT_BINARY_DIR}/chess-nx.nacp")
    set(CHESS_NRO "${CMAKE_CURRENT_BINARY_DIR}/chess-nx.nro")
    add_custom_command(TARGET chess-nx POST_BUILD
        COMMAND "${NACPTOOL}" --create "Chess NX" "DanyBOMB" "0.2.0"
                "${CHESS_NACP}" --titleid=010000000000D00D
        COMMAND "${ELF2NRO}" "$<TARGET_FILE:chess-nx>" "${CHESS_NRO}"
                --nacp=${CHESS_NACP}
                --icon=${CHESS_ICON}
                --romfsdir=${CHESS_ROMFS}
        BYPRODUCTS "${CHESS_NACP}" "${CHESS_NRO}"
        VERBATIM
    )
    set_property(TARGET chess-nx APPEND PROPERTY LINK_DEPENDS "${CHESS_ASSETS}")
else()
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/assets" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
    enable_testing()

    add_executable(chess-tests tests/chess_tests.cpp)
    target_link_libraries(chess-tests PRIVATE chess_core)
    add_test(NAME chess-rules-and-bot COMMAND chess-tests)

    add_executable(chess-ui-tests tests/ui_tests.cpp)
    target_link_libraries(chess-ui-tests PRIVATE chess_core chess_frontend)
    add_test(NAME chess-graphical-ui COMMAND chess-ui-tests)
    set_tests_properties(chess-graphical-ui PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
    )

    add_executable(chess-lichess-tests tests/lichess_tests.cpp)
    target_link_libraries(chess-lichess-tests PRIVATE chess_frontend)
    add_test(NAME lichess-protocol-parsing COMMAND chess-lichess-tests)

    add_executable(chess-token-tests tests/lichess_token_tests.cpp)
    target_link_libraries(chess-token-tests PRIVATE chess_frontend)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME lichess-personal-token
                 COMMAND "${Python3_EXECUTABLE}"
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/lichess_token_harness.py"
                         "$<TARGET_FILE:chess-token-tests>")
    endif()

endif()
