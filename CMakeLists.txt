cmake_minimum_required(VERSION 3.22)
project(VocalPitchEditor VERSION 26.12.20 LANGUAGES C CXX)
set(VPE_VERSION_STRING "v261220A" CACHE STRING "Display version (release date YYMMDD + letter)")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

option(VPE_BUILD_TESTS "Build the offline core test tool" OFF)
set(VPE_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/JUCE" CACHE PATH "Path to JUCE (7.0.x)")

if(EXISTS "${VPE_JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${VPE_JUCE_DIR}" JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 7.0.12
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------- WORLD vocoder
set(WORLD_SOURCES
    vendor/world/cheaptrick.cpp
    vendor/world/common.cpp
    vendor/world/d4c.cpp
    vendor/world/dio.cpp
    vendor/world/fft.cpp
    vendor/world/harvest.cpp
    vendor/world/matlabfunctions.cpp
    vendor/world/stonemask.cpp
    vendor/world/synthesis.cpp)

add_library(vpe_world STATIC ${WORLD_SOURCES})
target_include_directories(vpe_world PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/vendor/world")

set(VPE_CORE_SOURCES
    Source/WorldEngine.cpp
    Source/Project.cpp
    Source/ProjectFile.cpp
    Source/ChunkRenderer.cpp)

# ---------------------------------------------------------------- MP3 export (libmp3lame)
option(VPE_MP3_EXPORT "Enable MP3 export (libmp3lame)" ON)
set(VPE_MP3_FOUND FALSE)
if(VPE_MP3_EXPORT)
    if(MINGW AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/lame/lib/mingw-x86_64/libmp3lame.a")
        add_library(vpe_lame STATIC IMPORTED)
        set_target_properties(vpe_lame PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/vendor/lame/lib/mingw-x86_64/libmp3lame.a"
                                                INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/vendor/lame/include")
        set(VPE_MP3_FOUND TRUE)
    else()
        set(VPE_LAME_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/vendor/lame/include")
        find_library(VPE_LAME_LIB mp3lame HINTS /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE} /usr/lib64 /opt/homebrew/lib)
        if(VPE_LAME_INCLUDE AND VPE_LAME_LIB)
            add_library(vpe_lame STATIC IMPORTED)
            set_target_properties(vpe_lame PROPERTIES IMPORTED_LOCATION "${VPE_LAME_LIB}" INTERFACE_INCLUDE_DIRECTORIES "${VPE_LAME_INCLUDE}")
            set(VPE_MP3_FOUND TRUE)
        endif()
    endif()
endif()

# ---------------------------------------------------------------- offline test tool
if(VPE_BUILD_TESTS)
    add_executable(vpe_core_test ${VPE_CORE_SOURCES} tools/core_test.cpp)
    target_link_libraries(vpe_core_test PRIVATE vpe_world juce::juce_core juce::juce_recommended_config_flags)
    target_compile_definitions(vpe_core_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)

    add_executable(vpe_player_test ${VPE_CORE_SOURCES} Source/ChunkPlayer.cpp tools/player_test.cpp)
    target_include_directories(vpe_player_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    target_compile_definitions(vpe_player_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(vpe_player_test PRIVATE vpe_world juce::juce_core juce::juce_audio_formats juce::juce_recommended_config_flags)

    add_executable(vpe_project_test ${VPE_CORE_SOURCES} tools/project_test.cpp)
    target_include_directories(vpe_project_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    target_compile_definitions(vpe_project_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(vpe_project_test PRIVATE vpe_world juce::juce_core juce::juce_recommended_config_flags)
endif()

# ---------------------------------------------------------------- GUI application
if(MSVC)
    add_compile_options(/utf-8)
endif()
juce_add_gui_app(VocalPitchEditor
    PRODUCT_NAME "XianXiuYin"
    COMPANY_NAME "Lyra Studio"
    VERSION ${PROJECT_VERSION})

set(VPE_UI_SOURCES
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/PianoRoll.cpp
    Source/AppLookAndFeel.cpp
    Source/ChunkPlayer.cpp)

target_sources(VocalPitchEditor PRIVATE ${VPE_CORE_SOURCES} ${VPE_UI_SOURCES} Source/Mp3Export.cpp)

target_compile_definitions(VocalPitchEditor PRIVATE
    VPE_VERSION_STRING="${VPE_VERSION_STRING}"
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:VocalPitchEditor,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:VocalPitchEditor,JUCE_VERSION>")

target_link_libraries(VocalPitchEditor PRIVATE
    vpe_world
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_dsp
    juce::juce_recommended_config_flags)
if(VPE_MP3_FOUND)
    target_compile_definitions(VocalPitchEditor PRIVATE VPE_HAVE_MP3=1)
    target_link_libraries(VocalPitchEditor PRIVATE vpe_lame)
    message(STATUS "MP3 export enabled (libmp3lame)")
else()
    target_compile_definitions(VocalPitchEditor PRIVATE VPE_HAVE_MP3=0)
    message(STATUS "MP3 export disabled (libmp3lame not found)")
endif()

if(MINGW)
    target_link_options(VocalPitchEditor PRIVATE -static -static-libgcc -static-libstdc++)
    target_compile_options(VocalPitchEditor PRIVATE -w)
    target_compile_options(vpe_world PRIVATE -w)
endif()
