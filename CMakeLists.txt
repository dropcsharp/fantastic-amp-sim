# Receptet som talar om hur programmet byggs, samma recept på Mac, Windows och Linux.
cmake_minimum_required(VERSION 3.24)
project(FantasticAmpSim VERSION 0.5.0 LANGUAGES C CXX)
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

# Bakar in Windows-biblioteken så att inget extra behöver installeras.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Hämtar JUCE (ljud + gränssnitt) och NAM (spelar upp .nam-förstärkare).
include(FetchContent)
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
FetchContent_Declare(namcore GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore GIT_TAG v0.6.2
                     SOURCE_SUBDIR does-not-exist)  # vi använder bara källkoden, inte deras eget byggrecept
FetchContent_MakeAvailable(juce namcore)

set(FORMATS Standalone VST3)
if(APPLE)
  list(APPEND FORMATS AU)
endif()

# Loggor och typsnitt bakas in i programmet.
juce_add_binary_data(RigformAssets SOURCES Assets/rigform-logo.svg Assets/lindberg-digital.png
  Assets/fonts/Inter-Medium.ttf Assets/fonts/Inter-SemiBold.ttf Assets/fonts/IBMPlexMono-Medium.ttf)
set_target_properties(RigformAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

# OBS: PLUGIN_CODE, PLUGIN_MANUFACTURER_CODE och BUNDLE_ID får aldrig ändras. Då hittar
# gamla projekt inte längre pluginet, även om namnet nu är RIGFORM.
juce_add_plugin(FantasticAmpSim
  PRODUCT_NAME "RIGFORM"
  DESCRIPTION "All-in-one guitar processing suite"
  ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/Assets/rigform-icon.png
  COMPANY_NAME "Lindberg Digital"
  BUNDLE_ID se.lindbergdigital.fantasticampsim
  PLUGIN_MANUFACTURER_CODE LiDi
  PLUGIN_CODE Dfas
  FORMATS ${FORMATS}
  IS_SYNTH FALSE
  VST3_CATEGORIES Fx Distortion
  AU_MAIN_TYPE kAudioUnitType_Effect
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "Behövs för att höra din gitarr."
  COPY_PLUGIN_AFTER_BUILD FALSE)

file(GLOB NAM_SOURCES CONFIGURE_DEPENDS ${namcore_SOURCE_DIR}/NAM/*.cpp ${namcore_SOURCE_DIR}/NAM/wavenet/*.cpp)

# NAM byggs som ett eget bibliotek som både programmet och testet använder,
# så att testet hittar samma fel som du skulle göra.
add_library(namamp STATIC ${NAM_SOURCES})
target_include_directories(namamp SYSTEM PUBLIC
  ${namcore_SOURCE_DIR} ${namcore_SOURCE_DIR}/NAM ${namcore_SOURCE_DIR}/Dependencies/eigen
  ${namcore_SOURCE_DIR}/Dependencies/nlohmann ${namcore_SOURCE_DIR}/Dependencies/AudioDSPTools)
target_compile_definitions(namamp PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST
  $<$<PLATFORM_ID:Windows>:NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES>)
set_target_properties(namamp PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(MSVC)
  target_compile_options(namamp PRIVATE /bigobj /utf-8)
endif()

target_sources(FantasticAmpSim PRIVATE
  Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Style.cpp Source/NamAmp.cpp)

target_compile_definitions(FantasticAmpSim PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0
  JUCE_ASIO=1                       # snabb ljuddrivrutin på Windows (Focusrite ASIO)
  JUCE_MODAL_LOOPS_PERMITTED=0)

if(MSVC)
  target_compile_options(FantasticAmpSim PRIVATE /bigobj /utf-8)
endif()

target_link_libraries(FantasticAmpSim
  PRIVATE namamp RigformAssets juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

# Automatiskt ljudtest (körs av datorn, inte av dig).
option(BUILD_AMP_TESTS "Bygg ljudtestet" OFF)
if(BUILD_AMP_TESTS)
  juce_add_console_app(AmpTest PRODUCT_NAME AmpTest)
  target_sources(AmpTest PRIVATE Tests/AmpTest.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Style.cpp Source/NamAmp.cpp)
  target_compile_definitions(AmpTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1
    AMP_TEST=1 JucePlugin_VersionString="test")
  if(MSVC)
    target_compile_options(AmpTest PRIVATE /bigobj /utf-8)
  endif()
  target_link_libraries(AmpTest PRIVATE namamp RigformAssets juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
  juce_add_console_app(CloneLab PRODUCT_NAME CloneLab)
  target_sources(CloneLab PRIVATE Tests/CloneLab.cpp Source/NamAmp.cpp)
  target_compile_definitions(CloneLab PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
  target_link_libraries(CloneLab PRIVATE namamp juce::juce_audio_formats juce::juce_dsp juce::juce_recommended_config_flags)
endif()
