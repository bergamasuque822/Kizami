cmake_minimum_required(VERSION 3.22)
# Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
# SPDX-License-Identifier: GPL-3.0-or-later
# GPL v3 で公開するので、JUCE の起動画面は表示しない (JUCE_DISPLAY_SPLASH_SCREEN=0)。
# ソースを公開しない形で配るときは、JUCE の商用ライセンスが別に必要。
project(Kizami VERSION 0.15.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8)
endif()

# 手元に JUCE 7 があれば -DJUCE_DIR=... で指定。なければ自動で取得します。
set(JUCE_DIR "" CACHE PATH "Path to a JUCE 7 checkout")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 7.0.12
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# MP3 書き出し (LAME 3.100, LGPL)
file(GLOB LAME_SOURCES Libs/lame/libmp3lame/*.c)
add_library(KizamiLame STATIC ${LAME_SOURCES})
target_include_directories(KizamiLame PUBLIC Libs/lame/include PRIVATE Libs/lame Libs/lame/libmp3lame)
target_compile_definitions(KizamiLame PRIVATE HAVE_CONFIG_H)
set_target_properties(KizamiLame PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
    target_compile_options(KizamiLame PRIVATE -w)
endif()

juce_add_binary_data(KizamiFonts SOURCES Fonts/Barlow-Medium.ttf Fonts/Barlow-SemiBold.ttf Assets/icon-512.png Assets/THIRD-PARTY-LICENSES.txt)

juce_add_plugin(Kizami
    PRODUCT_NAME "Kizami"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon-512.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon-48.png"
    COMPANY_NAME "Kizami"
    COMPANY_COPYRIGHT "Copyright (C) 2026 Sakamoto Mahito"
    BUNDLE_ID com.kizami.sampler
    PLUGIN_MANUFACTURER_CODE Kzmi
    PLUGIN_CODE Kzm1
    FORMATS VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Instrument Sampler
    VST3_AUTO_MANIFEST FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Kizami PRIVATE
    Source/Engine.cpp
    Source/MasterFx.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(Kizami PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0 KIZAMI_VERSION="${PROJECT_VERSION}")

target_link_libraries(Kizami
    PRIVATE KizamiFonts KizamiLame juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags)
if(NOT MINGW)
    target_link_libraries(Kizami PUBLIC juce::juce_recommended_lto_flags)
endif()
if(MINGW)
    target_link_options(Kizami_VST3 PRIVATE -static -s)
    target_link_options(Kizami_Standalone PRIVATE -static -s)
endif()

option(KIZAMI_TESTS "Build the offline test program" OFF)
if(KIZAMI_TESTS)
    juce_add_console_app(KizamiTests)
    target_sources(KizamiTests PRIVATE Tests/Main.cpp
        Source/Engine.cpp Source/MasterFx.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(KizamiTests PRIVATE
        JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_DISPLAY_SPLASH_SCREEN=0 KIZAMI_VERSION="${PROJECT_VERSION}")
    if(MINGW)      # 本体をいくつも並べて試すので、既定の 1 MB では足りない
        target_link_options(KizamiTests PRIVATE -Wl,--stack,67108864)
    endif()
    target_link_libraries(KizamiTests PRIVATE KizamiFonts KizamiLame juce::juce_audio_utils juce::juce_dsp juce::juce_dsp
        juce::juce_recommended_config_flags)
endif()
