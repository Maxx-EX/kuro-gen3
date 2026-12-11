# ============================================================================
# KURO Engine Gen3 — CMake 交叉编译脚本
# 目标：单个共享库 libkuro.so（arm64-v8a / armeabi-v7a / x86_64）
# ============================================================================
cmake_minimum_required(VERSION 3.22.1)
project(kuro C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(KURO_ENGINE_SRC
    engine/k_engine.c

    engine/core/k_arena.c
    engine/core/k_json.c
    engine/core/k_log.c

    engine/io/k_asset.c
    engine/io/k_qoi.c

    engine/platform/k_audio.c
    engine/platform/k_input.c
    engine/platform/k_platform_android.c

    engine/render/k_batch.c
    engine/render/k_camera.c
    engine/render/k_font.c
    engine/render/k_gfx.c
    engine/render/k_ui.c
)

set(KURO_GAME_SRC
    game/game_boot.c
    game/residue.c
)

add_library(kuro SHARED ${KURO_ENGINE_SRC} ${KURO_GAME_SRC})

target_include_directories(kuro PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/engine
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/core
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/io
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/platform
    ${CMAKE_CURRENT_SOURCE_DIR}/engine/render
    ${CMAKE_CURRENT_SOURCE_DIR}/game
)

find_library(log-lib log)
find_library(android-lib android)
find_library(egl-lib EGL)
find_library(gles-lib GLESv3)
find_library(aaudio-lib aaudio)

target_link_libraries(kuro
    ${log-lib}
    ${android-lib}
    ${egl-lib}
    ${gles-lib}
    ${aaudio-lib}
    m
)

target_compile_options(kuro PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -Wno-sign-compare
    -O2
    -fno-math-errno
)

# 发布包体积：去掉不需要的符号与调试信息
target_link_options(kuro PRIVATE -Wl,--gc-sections -Wl,--no-undefined)