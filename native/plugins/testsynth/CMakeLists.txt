# PhaseTestSynth: minimal 8-voice saw + ADSR VST3 used to prove plugin hosting. Work package D.
# The app's directory-wide JUCE config (web browser on, VST3 hosting on) is for the host; this plugin
# is a separate binary with its own JUCE copy, so strip those macros here and let juce_add_plugin set its own.
get_directory_property(_phase_defs COMPILE_DEFINITIONS)
list(REMOVE_ITEM _phase_defs JUCE_WEB_BROWSER=1 JUCE_PLUGINHOST_VST3=1 JUCE_JACK=1 JUCE_ALSA=1)
set_directory_properties(PROPERTIES COMPILE_DEFINITIONS "${_phase_defs}")

juce_add_plugin(PhaseTestSynth
    COMPANY_NAME "PHASE"
    PRODUCT_NAME "PhaseTestSynth"
    VERSION ${PROJECT_VERSION}
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    PLUGIN_MANUFACTURER_CODE Phse
    PLUGIN_CODE Phts
    VST3_CATEGORIES Instrument Synth)

target_sources(PhaseTestSynth PRIVATE src/TestSynth.cpp)
target_compile_definitions(PhaseTestSynth PUBLIC JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(PhaseTestSynth
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Bundle path of the built VST3 (generator expression; usable from targets defined earlier, e.g. the
# hosting test). The plain cache var is the same path for single-config generators.
set(PHASE_TEST_PLUGIN_PATH_GENEX "$<TARGET_GENEX_EVAL:PhaseTestSynth_VST3,$<TARGET_PROPERTY:PhaseTestSynth_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>" CACHE INTERNAL "")
set(PHASE_TEST_PLUGIN_PATH
    "${CMAKE_CURRENT_BINARY_DIR}/PhaseTestSynth_artefacts/${CMAKE_BUILD_TYPE}/VST3/PhaseTestSynth.vst3"
    CACHE INTERNAL "Path of the built PhaseTestSynth.vst3 bundle")
