# Outil hors plugin : compile MasterMix sous Linux, vérifie le moteur et exporte des captures PNG
cmake_minimum_required(VERSION 3.22)
project(MasterMixRender VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
add_subdirectory(${JUCE_DIR} JUCE)
set(W ${CMAKE_CURRENT_SOURCE_DIR}/../..)
file(STRINGS ${W}/CMakeLists.txt MM_PRJ REGEX "^project\\(MasterMix VERSION")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" MM_VER "${MM_PRJ}")
juce_add_binary_data(MasterMixAssets SOURCES ${W}/logo/NineHandsLogoWhite.svg ${W}/logo/NineHandsLogoBlack.svg
  ${W}/fonts/Poppins-Regular.ttf ${W}/fonts/Poppins-Medium.ttf ${W}/fonts/Poppins-Bold.ttf ${W}/fonts/IBMPlexMono-SemiBold.ttf)
juce_add_console_app(MasterMixRender PRODUCT_NAME "MasterMixRender")
target_sources(MasterMixRender PRIVATE main.cpp ${W}/PluginProcessor.cpp ${W}/PluginEditor.cpp ${W}/Pages.cpp ${W}/Report.cpp ${W}/WindowMinSize.cpp
  ${W}/engines/qmix/PluginProcessor.cpp ${W}/engines/lmix/PluginProcessor.cpp ${W}/engines/compmix/PluginProcessor.cpp ${W}/engines/premix/PluginProcessor.cpp)
target_include_directories(MasterMixRender PRIVATE ${W})
target_compile_definitions(MasterMixRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ALSA=0 JUCE_JACK=0
  JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XSHM=0 JucePlugin_Name="MasterMix" JucePlugin_VersionString="${MM_VER}"
  JucePlugin_Build_VST3=0 JUCE_STANDALONE_APPLICATION=1 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(MasterMixRender PRIVATE MasterMixAssets juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp juce::juce_recommended_config_flags)
