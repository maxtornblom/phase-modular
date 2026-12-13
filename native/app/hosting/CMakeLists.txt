# Stub (day-0 contract). Work package D owns this file.
add_library(phase_hosting STATIC PluginHost_stub.cpp)
target_include_directories(phase_hosting PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(phase_hosting PUBLIC juce::juce_audio_processors juce::juce_audio_utils)
target_compile_definitions(phase_hosting PUBLIC JUCE_PLUGINHOST_VST3=1)
