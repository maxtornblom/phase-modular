# The PHASE app: a Qt Quick UI over the C++ engine (native/core), JUCE only for the audio device.
# Configure/build:  cmake -S native/app -B native/build/app -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build native/build/app
cmake_minimum_required(VERSION 3.22)
project(phase_app VERSION 0.4.4 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.7 REQUIRED COMPONENTS Quick Network Test)
qt_standard_project_setup(REQUIRES 6.5)

# JUCE's audio device layer only (no windows). native/build/juce-src can hold a checkout to reuse.
include(FetchContent)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../build/juce-src/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../build/juce-src" CACHE PATH "")
endif()
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.18-security GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(juce)
add_compile_definitions(JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_REPORT_APP_USAGE=0 JUCE_STANDALONE_APPLICATION=1
    $<$<PLATFORM_ID:Linux>:JUCE_JACK=1> $<$<PLATFORM_ID:Linux>:JUCE_ALSA=1>)   # (Windows: JUCE's own WASAPI and DirectSound)
if(MSVC)
    add_compile_options(/utf-8 /bigobj)
    add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
endif()

# The engine is plain C++ with no JUCE: it links straight into the Qt app.
set(PHASE_CORE_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(../core ${CMAKE_BINARY_DIR}/core)

qt_add_executable(phase main.cpp EngineExport.cpp EngineAudition.cpp)
set_source_files_properties(Prefs.qml Help.qml Theme.qml Skin.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# the rack's hardware, drawn by scripts/draw-rack-art.py
file(GLOB PHASE_ART RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS art/*.png panels/*.jpg)   # (panels: scripts/bake-panels.sh)
qt_add_qml_module(phase
    URI Phase
    VERSION 1.0
    QML_FILES LevelMeter.qml EqCurve.qml RackStrip.qml SendsStrip.qml ClipContent.qml ArrangeOverview.qml AutomationPicker.qml Prefs.qml Theme.qml Help.qml Main.qml Rack.qml ModuleBox.qml CableLine.qml Btn.qml
        DragNumber.qml Sheet.qml Tick.qml ExportDialog.qml SettingsDialog.qml WelcomeDialog.qml StyleManager.qml NoteItem.qml UpdateDialog.qml TipLayer.qml TopBar.qml ActionBar.qml Tip.qml RackThumb.qml Icon.qml
        Logo.qml BottomBar.qml PanelFrame.qml EdgeGrip.qml
        Choice.qml Knob.qml DrumGrid.qml StepStrip.qml FilterCurve.qml AcidGrid.qml AcidFace.qml SliderBank.qml PanelGraph.qml ShapeGraph.qml PanelPlate.qml Fader1.qml MixerLanes.qml ContextMenu.qml Sidebar.qml RackTabs.qml LiveMeter.qml ChordStrip.qml RackText.qml Fader.qml MixerStrip.qml MixerPanel.qml Rail.qml RacksPanel.qml ArrangePanel.qml SmallBtn.qml
        Skin.qml MasterKnob.qml RingKnob.qml Waves.qml RackTools.qml
    RESOURCES routes.mjs lettering.mjs ${PHASE_ART}
    SOURCES EngineController.h EngineController.cpp PatchLoader.h PatchLoader.cpp AudioOut.h AudioOut.cpp EngineExport.cpp EngineAudition.cpp Updater.h Updater.cpp ScopeView.h ScopeView.cpp Visualizer.h Visualizer.cpp MasterAnalyser.h MasterAnalyser.cpp)
qt_add_resources(phase icons PREFIX "/" BASE "packaging" FILES packaging/phase.svg)
qt_add_resources(phase fonts PREFIX "/" FILES fonts/Inter-Regular.ttf fonts/Inter-Medium.ttf fonts/Inter-SemiBold.ttf fonts/Inter-Bold.ttf)
if(WIN32)   # the program's icon and version details
    enable_language(RC)
    target_sources(phase PRIVATE packaging/phase.rc)
    string(REPLACE "." "," PHASE_VERSION_COMMAS "${PROJECT_VERSION}.0")
    set_source_files_properties(packaging/phase.rc PROPERTIES
        COMPILE_DEFINITIONS "PHASE_VERSION=\"${PROJECT_VERSION}\";PHASE_VERSION_COMMAS=${PHASE_VERSION_COMMAS}")
endif()
target_compile_definitions(phase PRIVATE PHASE_APP_VERSION="${PROJECT_VERSION}")
target_link_libraries(phase PRIVATE Qt6::Quick Qt6::Network Qt6::Test phase_core juce::juce_audio_devices juce::juce_recommended_config_flags)

# the updater's own tests, against a made-up release in a temporary folder: cmake --build . --target phase_updater_test
qt_add_executable(phase_updater_test EXCLUDE_FROM_ALL tests/updater_test.cpp Updater.h Updater.cpp)
target_include_directories(phase_updater_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(phase_updater_test PRIVATE Qt6::Quick Qt6::Network Qt6::Test)

# ---- packaging: `cmake --install` puts the program, the logic bundle (run scripts/bundle-logic.mjs first), the desktop entry and the icon in place
set(PHASE_LOGIC ${CMAKE_CURRENT_SOURCE_DIR}/data/logic.js)
add_custom_target(phase_logic ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PHASE_LOGIC} $<TARGET_FILE_DIR:phase>/logic.js
    COMMENT "logic bundle next to the program")
add_dependencies(phase_logic phase)
install(TARGETS phase RUNTIME DESTINATION bin COMPONENT phase)
install(FILES ${PHASE_LOGIC} DESTINATION share/phase COMPONENT phase)
install(FILES packaging/phase.desktop DESTINATION share/applications COMPONENT phase)
install(FILES packaging/phase.svg DESTINATION share/icons/hicolor/scalable/apps COMPONENT phase)
