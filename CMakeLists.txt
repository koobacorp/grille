cmake_minimum_required(VERSION 3.22)
project(GRILLE VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()

add_executable(grille_engine_tests tests/test_engine.cpp)
target_include_directories(grille_engine_tests PRIVATE src/engine tests)
add_test(NAME engine COMMAND grille_engine_tests)

option(GRILLE_ENGINE_ONLY "Build dependency-free engine tests only" OFF)
if(GRILLE_ENGINE_ONLY)
  return()
endif()

if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
  add_subdirectory(JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(Grille
  VERSION 1.0.0
  COMPANY_NAME koobacorp
  COMPANY_WEBSITE "https://github.com/koobacorp"
  BUNDLE_ID com.koobacorp.grille
  PLUGIN_MANUFACTURER_CODE Koob
  PLUGIN_CODE Grll
  FORMATS VST3
  PRODUCT_NAME "GRILLE"
  DESCRIPTION "GRILLE mic emulation"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx EQ)
target_sources(Grille PRIVATE src/plugin/PluginProcessor.cpp src/plugin/PluginEditor.cpp)
target_include_directories(Grille PUBLIC src/engine src/plugin)
target_compile_definitions(Grille PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
  JUCE_USE_CAMERA=0 JUCE_USE_FLAC=0 JUCE_USE_OGGVORBIS=0 JUCE_USE_MP3AUDIOFORMAT=0 JUCE_STRICT_REFCOUNTEDPOINTER=1)
target_link_libraries(Grille PRIVATE juce::juce_audio_utils juce::juce_gui_basics
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
target_compile_options(Grille PUBLIC $<$<CONFIG:Release>:-O3>)
set_target_properties(Grille PROPERTIES VISIBILITY_INLINES_HIDDEN ON CXX_VISIBILITY_PRESET hidden)
if(APPLE)
  target_link_options(Grille PUBLIC -Wl,-dead_strip)
endif()

option(GRILLE_BUILD_TOOLS "Build JUCE plugin tests and UI screenshots" ON)
if(GRILLE_BUILD_TOOLS)
  juce_add_console_app(grille_plugin_tests PRODUCT_NAME grille_plugin_tests)
  target_sources(grille_plugin_tests PRIVATE tests/plugin_tests.cpp)
  target_include_directories(grille_plugin_tests PRIVATE src/engine src/plugin tests $<TARGET_PROPERTY:Grille,INCLUDE_DIRECTORIES>)
  target_compile_definitions(grille_plugin_tests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 $<TARGET_PROPERTY:Grille,COMPILE_DEFINITIONS>)
  target_link_libraries(grille_plugin_tests PRIVATE Grille juce::juce_recommended_config_flags)
  file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/shots)
  add_test(NAME plugin_tests COMMAND grille_plugin_tests WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/shots)
endif()
