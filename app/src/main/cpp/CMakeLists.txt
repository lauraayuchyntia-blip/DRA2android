cmake_minimum_required(VERSION 3.22.1)
project(dra2_native LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(dra2_native SHARED
    iso9660.cpp
    res_archive.cpp
    surf_decoder.cpp
    bmsh_decoder.cpp
    rdms_decoder.cpp
    body_loader.cpp
    banm_loader.cpp
    skeleton_skinning.cpp
    game_world.cpp
    gshd_loader.cpp
    lua_loader.cpp
    lua_runtime.cpp
    wave_decoder.cpp
    audio_player.cpp
    touch_input.cpp
    gles_renderer.cpp
    gs_hle.cpp
    engine_diagnostics.cpp
    recomp_stubs.cpp
    recomp_bridge.cpp
    native_bridge.cpp
)

target_include_directories(dra2_native PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(dra2_native
    GLESv3
    EGL
    android
    OpenSLES
    log
)

option(DRA2_ENABLE_LUA_VM "Fetch and link embedded Lua 5.4 VM for live LUA.RES execution" OFF)
if(DRA2_ENABLE_LUA_VM)
    include(FetchContent)
    FetchContent_Declare(
        lua_src
        URL https://www.lua.org/ftp/lua-5.4.7.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(lua_src)
    file(GLOB LUA_C_SOURCES "${lua_src_SOURCE_DIR}/src/*.c")
    list(REMOVE_ITEM LUA_C_SOURCES "${lua_src_SOURCE_DIR}/src/lua.c" "${lua_src_SOURCE_DIR}/src/luac.c")
    add_library(dra2_lua_vm STATIC ${LUA_C_SOURCES})
    target_include_directories(dra2_lua_vm PUBLIC "${lua_src_SOURCE_DIR}/src")
    target_link_libraries(dra2_native dra2_lua_vm)
    target_compile_definitions(dra2_native PRIVATE DRA2_ENABLE_LUA_VM=1)
endif()

# Optional private hook: link PS2Recomp unity-build output generated via recomp/build_recomp.sh.
# Keeps public GitHub Actions builds green when copyrighted game-derived sources are absent.
set(DRA2_RECOMP_UNITY_DIR "" CACHE PATH "Path to folder containing recomp_sources.cmake from generate_unity_build.py")
set(DRA2_PS2RECOMP_RUNTIME_DIR "" CACHE PATH "Path to PS2Recomp runtime headers directory (ps2_runtime.h, etc.)")
if(DRA2_RECOMP_UNITY_DIR AND EXISTS "${DRA2_RECOMP_UNITY_DIR}/recomp_sources.cmake")
    include("${DRA2_RECOMP_UNITY_DIR}/recomp_sources.cmake")
    add_library(dra2_recomp_game STATIC ${DRA2_RECOMP_SOURCES})
    target_include_directories(dra2_recomp_game PRIVATE ${DRA2_RECOMP_INCLUDE_DIRS})
    if(DRA2_PS2RECOMP_RUNTIME_DIR)
        target_include_directories(dra2_recomp_game PRIVATE "${DRA2_PS2RECOMP_RUNTIME_DIR}")
    endif()
    target_link_libraries(dra2_native dra2_recomp_game)
    target_compile_definitions(dra2_native PRIVATE DRA2_HAS_RECOMP_GAME=1)
    message(STATUS "DRA2: Linking private PS2Recomp unity build from ${DRA2_RECOMP_UNITY_DIR}")
endif()
