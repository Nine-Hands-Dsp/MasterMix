cmake_minimum_required(VERSION 3.22)

# macOS : binaire universel (Apple Silicon + Intel), macOS 10.13 minimum (avant project())
if(APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()

project(MasterMix VERSION 1.6.0)

# JUCE 8.0.15, sans git : -DJUCE_DIR=<dossier>, ou un dossier JUCE/ à côté de ce fichier, sinon l'archive zip officielle
if(JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
  add_subdirectory("${JUCE_DIR}" JUCE)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
  add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/JUCE" JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.15.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_binary_data(MasterMixAssets SOURCES
  logo/NineHandsLogoWhite.svg logo/NineHandsLogoBlack.svg
  fonts/Poppins-Regular.ttf fonts/Poppins-Medium.ttf fonts/Poppins-Bold.ttf fonts/IBMPlexMono-SemiBold.ttf)

juce_add_plugin(MasterMix
  COMPANY_NAME "NINE HANDS | DSP"
  PLUGIN_MANUFACTURER_CODE Wiga
  PLUGIN_CODE WgMm
  FORMATS VST3
  VST3_CATEGORIES Fx Mastering Dynamics EQ
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  PRODUCT_NAME "MasterMix"
  BUNDLE_ID "com.ninehandsdsp.mastermix"
  COPY_PLUGIN_AFTER_BUILD FALSE)

# moteurs d'origine (QMix, LMix, CompMix, PreMix) : même code audio que les plugins seuls (tools/import_engines.py)
target_sources(MasterMix PRIVATE
  PluginProcessor.cpp PluginEditor.cpp Pages.cpp Report.cpp
  engines/qmix/PluginProcessor.cpp engines/lmix/PluginProcessor.cpp
  engines/compmix/PluginProcessor.cpp engines/premix/PluginProcessor.cpp)

# verrou de taille de la fenetre du DAW (jamais sous 60 %, jamais au-dela de 150 %)
if(APPLE)
  target_sources(MasterMix PRIVATE WindowMinSize.mm)
  target_link_libraries(MasterMix PRIVATE "-framework Cocoa")
else()
  target_sources(MasterMix PRIVATE WindowMinSize.cpp)
endif()
if(WIN32)
  target_link_libraries(MasterMix PRIVATE comctl32 user32)
endif()
# sources en UTF-8 (textes français de l'interface)
if(MSVC)
  target_compile_options(MasterMix PRIVATE /utf-8 /bigobj)
endif()

target_compile_definitions(MasterMix PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0
  JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(MasterMix
  PRIVATE
    MasterMixAssets
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
