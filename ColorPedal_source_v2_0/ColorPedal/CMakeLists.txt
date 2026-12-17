cmake_minimum_required(VERSION 3.22)
project(ColorPedal VERSION 2.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# --- Neural Amp Modeler (MIT): проигрывание слепков .nam ---
# SOURCE_SUBDIR указывает в пустоту — так библиотеки только скачиваются, без их собственных CMake-проектов
FetchContent_Declare(nam_core
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG a17870c3b0dfc0a3a49dc053d6f34d6bd2e7a018
    GIT_SUBMODULES ""
    SOURCE_SUBDIR do_not_build)
FetchContent_Declare(eigen
    URL https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR do_not_build)
FetchContent_MakeAvailable(nam_core eigen)

file(GLOB_RECURSE NAM_SOURCES CONFIGURE_DEPENDS "${nam_core_SOURCE_DIR}/NAM/*.cpp")
# OBJECT, а не STATIC: иначе линкер выкинет регистрацию архитектур моделей (WaveNet, LSTM, A2)
add_library(nam_core_lib OBJECT ${NAM_SOURCES})
target_include_directories(nam_core_lib SYSTEM PUBLIC
    "${nam_core_SOURCE_DIR}"
    "${nam_core_SOURCE_DIR}/Dependencies/nlohmann"
    "${eigen_SOURCE_DIR}")
target_compile_definitions(nam_core_lib PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST)
target_compile_options(nam_core_lib PRIVATE -O3 -w)
set_target_properties(nam_core_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)

juce_add_plugin(ColorPedal
    COMPANY_NAME "Color Pedal"
    BUNDLE_ID com.colorpedal.multieffect
    PLUGIN_MANUFACTURER_CODE Clpd
    PLUGIN_CODE Cpd1
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Color Pedal processes sound from your guitar, microphone or audio interface."
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    VST3_CATEGORIES Fx
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "Color Pedal")

target_sources(ColorPedal PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/nam/NamHost.cpp)

target_compile_definitions(ColorPedal PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(ColorPedal
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        nam_core_lib
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
