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
    gshd_loader.cpp
    lua_loader.cpp
    lua_runtime.cpp
    wave_decoder.cpp
    audio_player.cpp
    touch_input.cpp
    gles_renderer.cpp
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
