# phase_core: native DSP core (plain C++20, no JUCE). Work package C.
# Builds standalone (cmake -S native/core) or via add_subdirectory(core) from native/CMakeLists.txt.
cmake_minimum_required(VERSION 3.22)
project(phase_core LANGUAGES CXX)

if(PROJECT_IS_TOP_LEVEL)
  set(CMAKE_CXX_STANDARD 20)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

option(PHASE_SANITIZE "Build phase_core (and its tests) with ASan + UBSan" OFF)
if(PROJECT_IS_TOP_LEVEL)
  set(_phase_core_tests_default ON)
else()
  set(_phase_core_tests_default OFF)
endif()
option(PHASE_CORE_TESTS "Build the phase_core doctest suite" ${_phase_core_tests_default})
if(DEFINED PHASE_BUILD_TESTS AND PHASE_BUILD_TESTS)
  set(PHASE_CORE_TESTS ON)
endif()

add_library(phase_core STATIC
  src/Engine.cpp
  src/OfflineRenderer.cpp
  src/RackScore.cpp
  src/Semantics.cpp
  src/WavWriter.cpp
  src/modules/Drums.cpp
  src/modules/DrumSeq.cpp
  src/modules/Bass.cpp
  src/modules/Lead.cpp
  src/modules/Pad.cpp
  src/modules/Sequencer.cpp
  src/NoteRouting.cpp
  src/modules/Lfo.cpp
  src/ModRouting.cpp
  src/modules/Delay.cpp
  src/modules/Chorus.cpp
  src/modules/Flanger.cpp
  src/modules/Filter.cpp
  src/modules/Compressor.cpp
  src/modules/SpaceIR.cpp
  src/modules/Width.cpp
  src/modules/Reverb.cpp
  src/modules/MasterBus.cpp
  src/modules/Distortion.cpp
  src/modules/Bitcrusher.cpp
  src/modules/ExtraFx.cpp
  src/modules/SynthDrum.cpp
  src/modules/ModularCore.cpp
  src/modules/Generators.cpp
  src/modules/Sequencers.cpp
  src/modules/Perc4.cpp
  src/modules/Physical.cpp
  src/modules/Shapers.cpp
  src/modules/Filters2.cpp
  src/modules/Plug.cpp
  src/modules/PlugMods.cpp
  src/modules/PlugVoices.cpp
  src/modules/PlugSpaces.cpp
  src/modules/PlugHits.cpp
  src/modules/PlugTape.cpp
  src/modules/PlugLab.cpp
  src/modules/PlugSpeech.cpp
  src/modules/Sequencers2.cpp
  src/modules/Sequencers3.cpp
  src/modules/ToneGen.cpp
)
add_library(phase::core ALIAS phase_core)
target_include_directories(phase_core PUBLIC include PRIVATE src)
target_compile_features(phase_core PUBLIC cxx_std_20)
set_target_properties(phase_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

function(phase_core_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
  endif()
endfunction()
phase_core_warnings(phase_core)

if(PHASE_SANITIZE AND NOT MSVC)
  target_compile_options(phase_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
  target_link_options(phase_core PUBLIC -fsanitize=address,undefined)
endif()

if(PHASE_CORE_TESTS)
  include(FetchContent)
  FetchContent_Declare(doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG v2.5.3
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR _header_only_no_cmake) # populate only; we just need the header
  FetchContent_MakeAvailable(doctest)
  add_library(phase_doctest INTERFACE)
  target_include_directories(phase_doctest SYSTEM INTERFACE ${doctest_SOURCE_DIR})

  enable_testing()
  set(PHASE_TEST_OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/test-output)
  file(MAKE_DIRECTORY ${PHASE_TEST_OUTPUT_DIR})

  add_executable(phase_core_tests
    tests/main.cpp
    tests/test_rng_semantics.cpp
    tests/test_dsp.cpp
    tests/test_transport_clock.cpp
    tests/test_drums.cpp
    tests/test_engine.cpp
    tests/test_automation.cpp
    tests/test_strip.cpp
    tests/test_rack_score.cpp
    tests/test_theory_bass.cpp
    tests/test_lead.cpp
    tests/test_pad.cpp
    tests/test_sequencer.cpp
    tests/test_lfo.cpp
    tests/test_time_fx.cpp
    tests/test_effects.cpp
    tests/test_dynamics.cpp
    tests/test_presets.cpp
    tests/test_masterbus.cpp
    tests/test_extrafx.cpp
    tests/test_modular_clock.cpp
    tests/test_drumseq_voices.cpp
    tests/test_synthdrum.cpp
    tests/test_modularcore.cpp
    tests/test_generators.cpp
    tests/test_sequencers.cpp
    tests/test_perc4.cpp
    tests/test_physical.cpp
    tests/test_extra_ports.cpp
    tests/test_shapers.cpp
    tests/test_filters2.cpp
    tests/test_mixers.cpp
    tests/test_more_jacks.cpp
    tests/test_robot_talk.cpp
    tests/test_sequencers2.cpp
    tests/test_sequencers3.cpp
    tests/test_mixer_acid.cpp
    tests/test_metronome.cpp
    tests/test_plug.cpp
    tests/test_plug_mods.cpp
    tests/test_plug_voices.cpp
    tests/test_plug_spaces.cpp
    tests/test_plug_hits.cpp
    tests/test_plug_tape.cpp
    tests/test_plug_lab.cpp
    tests/test_plug_gates.cpp
    tests/test_stereo.cpp
    tests/test_stereo_fx.cpp)
  target_link_libraries(phase_core_tests PRIVATE phase_core phase_doctest)
  target_include_directories(phase_core_tests PRIVATE src tests)
  target_compile_definitions(phase_core_tests PRIVATE PHASE_TEST_OUTPUT_DIR="${PHASE_TEST_OUTPUT_DIR}")
  phase_core_warnings(phase_core_tests)
  add_test(NAME phase_core_tests COMMAND phase_core_tests)

  # Separate executable: replaces the global allocator to prove process() never allocates.
  add_executable(phase_core_alloc_test tests/main.cpp tests/test_alloc_guard.cpp)
  target_link_libraries(phase_core_alloc_test PRIVATE phase_core phase_doctest)
  target_include_directories(phase_core_alloc_test PRIVATE src tests)
  phase_core_warnings(phase_core_alloc_test)
  add_test(NAME phase_core_alloc_test COMMAND phase_core_alloc_test)
endif()
