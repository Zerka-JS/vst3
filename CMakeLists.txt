cmake_minimum_required(VERSION 3.22)
project(Reka VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)
juce_add_binary_data(RekaAssets SOURCES
    Assets/Fonts/BarlowSemiCondensed-Medium.ttf
    Assets/Fonts/BarlowSemiCondensed-SemiBold.ttf)

# A host recognises a plugin by its code: never change one, or saved sessions lose the plugin.
function(reka_plugin target name code source)
    juce_add_plugin(${target} PRODUCT_NAME "${name}" COMPANY_NAME "Reka"
        PLUGIN_MANUFACTURER_CODE Reka PLUGIN_CODE ${code} FORMATS VST3 ${ARGN})
    target_sources(${target} PRIVATE ${source})
    target_compile_definitions(${target} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_compile_options(${target} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
    target_link_libraries(${target} PRIVATE RekaAssets juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags)
endfunction()

reka_plugin(RekaEQ "Reka EQ" Rkch EQ/Plugin.cpp) # was called Reka Channel
reka_plugin(RekaImager "Reka Imager" Rkim Imager/Plugin.cpp VST3_CATEGORIES Fx Spatial)
reka_plugin(RekaHaas "Reka Haas" Rkhs Haas/Plugin.cpp VST3_CATEGORIES Fx Spatial)

# Typeface and graphics of the modern windows
juce_add_binary_data(ModernAssets HEADER_NAME ModernData.h NAMESPACE ModernData SOURCES
    Assets/Fonts/HankenGrotesk-Light.ttf
    Assets/Fonts/HankenGrotesk-Medium.ttf)
foreach(target RekaImager RekaHaas)
    target_link_libraries(${target} PRIVATE ModernAssets juce::juce_opengl)
endforeach()
