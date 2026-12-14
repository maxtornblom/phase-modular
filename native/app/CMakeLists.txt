# PhaseNative: JUCE app shell hosting the React UI in a WebBrowserComponent. Work package B1.
include(${PROJECT_SOURCE_DIR}/cmake/PhaseWebUI.cmake)

add_subdirectory(hosting)
# phase_hosting (owned by D) is a static lib that links JUCE modules, so it compiles its own copy of
# juce_gui_extra with JUCE_WEB_BROWSER=1 (set directory-wide) and needs the GTK/WebKit include paths.
# Its JUCE objects are never pulled at link time (PhaseNative defines the same symbols first).
# Long-term fix (D): link one shared JUCE static lib instead of the JUCE module targets.
if(UNIX AND NOT APPLE)
    target_link_libraries(phase_hosting PRIVATE juce::pkgconfig_JUCE_BROWSER_LINUX_DEPS)
elseif(WIN32)
    # same reason on Windows: its copy of juce_gui_extra needs the WebView2 headers (JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING)
    list(APPEND CMAKE_MODULE_PATH "${juce_SOURCE_DIR}/extras/Build/CMake")
    find_package(WebView2 REQUIRED)
    target_link_libraries(phase_hosting PRIVATE juce::juce_webview2)
endif()

set(PHASE_WEBUI_DIST "${PROJECT_SOURCE_DIR}/../dist" CACHE PATH "Built web UI (Vite dist/) to embed")
phase_add_webui(phase_webui
    DIST_DIR "${PHASE_WEBUI_DIST}"
    STUB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources/stub")

juce_add_gui_app(PhaseNative
    PRODUCT_NAME "PHASE Native"
    COMPANY_NAME "PHASE"
    VERSION ${PROJECT_VERSION}
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 TRUE # Windows: JUCE fetches the WebView2 SDK (NuGet) and links it statically; ignored elsewhere
    NEEDS_CURL FALSE)

target_sources(PhaseNative PRIVATE
    Main.cpp
    MainWindow.cpp
    WebView.cpp
    WebUiResources.cpp
    Bridge.cpp
    ProtocolCodec.cpp
    EngineHost.cpp
    HostServices.cpp
    TestPages.cpp
    MasterAnalyser.cpp)

target_include_directories(PhaseNative PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(PhaseNative PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:PhaseNative,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:PhaseNative,JUCE_VERSION>"
    PHASE_VERSION_STRING="${PROJECT_VERSION}")

target_link_libraries(PhaseNative
    PRIVATE
        phase_webui
        phase_core
        phase_hosting
        juce::juce_gui_extra
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- packaging: `cmake --install --component phase_app` (scripts/native.mjs package archives it) ----
# JUCE ships install rules of its own (cmake helpers, headers); only the phase_app component is the app.
# Linux:   <prefix>/bin/phase (the "PHASE Native" binary), share/applications/phase.desktop, share/icons/.../phase.png
# Windows: <prefix>/PHASE Native.exe
if(WIN32)
    install(TARGETS PhaseNative RUNTIME DESTINATION . COMPONENT phase_app)
else()
    install(PROGRAMS "$<TARGET_FILE:PhaseNative>" DESTINATION bin RENAME phase COMPONENT phase_app)
    install(FILES resources/linux/phase.desktop DESTINATION share/applications COMPONENT phase_app)
    install(FILES resources/linux/phase.png DESTINATION share/icons/hicolor/256x256/apps COMPONENT phase_app)
endif()
