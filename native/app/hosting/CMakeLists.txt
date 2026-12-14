# VST3 hosting (work package D).
add_library(phase_hosting STATIC PluginHost.cpp)
target_include_directories(phase_hosting PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(phase_hosting PUBLIC juce::juce_audio_processors juce::juce_audio_utils)
target_compile_definitions(phase_hosting PUBLIC JUCE_PLUGINHOST_VST3=1)

# Headless hosting test: scans/loads the PhaseTestSynth VST3 and renders offline.
# Run: ctest --test-dir <build>/app/hosting  (the top-level dir has no enable_testing()).
if(PHASE_BUILD_TESTS AND PHASE_BUILD_PLUGINS)
    enable_testing()
    juce_add_console_app(phase_hosting_test PRODUCT_NAME "phase_hosting_test" NEEDS_WEB_BROWSER TRUE NEEDS_WEBVIEW2 TRUE NEEDS_CURL FALSE)
    target_sources(phase_hosting_test PRIVATE tests/HostingTest.cpp)
    # The plugin target is defined later (plugins/testsynth); the generator expression resolves at generate time.
    target_compile_definitions(phase_hosting_test PRIVATE
        PHASE_TEST_PLUGIN_PATH="$<TARGET_GENEX_EVAL:PhaseTestSynth_VST3,$<TARGET_PROPERTY:PhaseTestSynth_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
    target_link_libraries(phase_hosting_test PRIVATE phase_hosting juce::juce_recommended_config_flags)
    add_dependencies(phase_hosting_test PhaseTestSynth_VST3)
    add_test(NAME phase_hosting_test COMMAND phase_hosting_test)
endif()
