cmake_minimum_required(VERSION 3.22)
project(RekaChannel VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(RekaChannel PRODUCT_NAME "Reka Channel" COMPANY_NAME "Reka"
    PLUGIN_MANUFACTURER_CODE Reka PLUGIN_CODE Rkch FORMATS VST3)
juce_add_binary_data(RekaAssets SOURCES
    Assets/Fonts/BarlowSemiCondensed-Medium.ttf
    Assets/Fonts/BarlowSemiCondensed-SemiBold.ttf)
target_sources(RekaChannel PRIVATE Plugin.cpp)
target_compile_definitions(RekaChannel PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(RekaChannel PRIVATE RekaAssets juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags)
