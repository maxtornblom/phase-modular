# PHASE native (JUCE 8 app shell + plain C++20 core). Work package B1 owns this file.
cmake_minimum_required(VERSION 3.22)
project(phase_native VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PHASE_BUILD_APP "Build the PhaseNative JUCE app" ON)
option(PHASE_BUILD_PLUGINS "Build the test plugins (native/plugins)" ON)
option(PHASE_BUILD_TESTS "Build tests" ON)

# The core never needs JUCE. PHASE_CORE_DIR lets a build use another checkout/snapshot of the core
# (e.g. the day-0 stub while native/core is being rewritten).
set(PHASE_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/core" CACHE PATH "phase_core source directory")
get_filename_component(_phase_core_dir_real "${PHASE_CORE_DIR}" REALPATH)
get_filename_component(_phase_core_dir_default "${CMAKE_CURRENT_SOURCE_DIR}/core" REALPATH)
if(NOT _phase_core_dir_real STREQUAL _phase_core_dir_default)
    message(WARNING "PHASE_CORE_DIR=${PHASE_CORE_DIR} is not native/core: this build links another core "
                    "(e.g. the silent day-0 stub). Reconfigure with -DPHASE_CORE_DIR=${_phase_core_dir_default} for the real engine.")
endif()
enable_testing() # top level, so ctest from native/build/<preset> sees the core and hosting tests
add_subdirectory("${PHASE_CORE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/core")

if(PHASE_BUILD_APP OR PHASE_BUILD_PLUGINS)
    include(FetchContent)
    # Pass -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE to reuse one checkout across build dirs.
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.18-security
        GIT_SHALLOW TRUE
        GIT_PROGRESS TRUE)
    FetchContent_MakeAvailable(juce)

    # JUCE modules are INTERFACE libraries whose sources are compiled into every consumer
    # (PhaseNative, phase_hosting, the test plugin). Every copy must see the same configuration
    # macros or we get ODR violations, so they are set directory-wide here.
    add_compile_definitions(
        JUCE_WEB_BROWSER=1
        JUCE_USE_CURL=0
        $<$<PLATFORM_ID:Windows>:JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1>
        $<$<PLATFORM_ID:Linux>:JUCE_JACK=1>
        $<$<PLATFORM_ID:Linux>:JUCE_ALSA=1>
        JUCE_PLUGINHOST_VST3=1
        JUCE_REPORT_APP_USAGE=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1)
endif()

if(PHASE_BUILD_APP)
    add_subdirectory(app)
endif()

if(PHASE_BUILD_PLUGINS)
    add_subdirectory(plugins/testsynth)
endif()
