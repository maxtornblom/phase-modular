# Embeds the built web UI (Vite dist/) into the app as one zip in BinaryData.
# Zip, not individual files: juce_add_binary_data flattens paths and Vite's hashed asset names could collide.
#
#   phase_add_webui(<binary-data-target> DIST_DIR <dir> STUB_DIR <dir>)
#
# Defines a static library <binary-data-target> exposing PhaseWebUIData::webui_zip / webui_zipSize
# (header PhaseWebUIData.h). The stub zip contains phase-stub.txt, detected at runtime (a compile definition would
# force every JUCE module in the consumer to recompile when dist/ appears or disappears).
# Must be called from the directory that links the target (custom-command outputs are directory-scoped).
function(phase_add_webui target)
    cmake_parse_arguments(ARG "" "DIST_DIR;STUB_DIR" "" ${ARGN})

    set(zip "${CMAKE_CURRENT_BINARY_DIR}/webui/webui.zip")
    set(src_dir "${ARG_DIST_DIR}")

    if(NOT EXISTS "${ARG_DIST_DIR}/index.html")
        message(WARNING "PHASE: ${ARG_DIST_DIR}/index.html not found - embedding a stub page. "
                        "Run `npm run build` at the repo root and re-run CMake to embed the real UI "
                        "(or use --dev-url / --webui-dir at runtime).")
        set(src_dir "${ARG_STUB_DIR}")
    endif()

    # CONFIGURE_DEPENDS: Vite renames hashed assets on every build; re-glob so the zip stays in sync.
    file(GLOB_RECURSE rel_files RELATIVE "${src_dir}" CONFIGURE_DEPENDS "${src_dir}/*")
    list(SORT rel_files)
    set(abs_files "")
    foreach(f IN LISTS rel_files)
        list(APPEND abs_files "${src_dir}/${f}")
    endforeach()

    add_custom_command(
        OUTPUT "${zip}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/webui"
        COMMAND "${CMAKE_COMMAND}" -E rm -f "${zip}"
        # Explicit relative file list: passing "." would produce "./index.html" entry names.
        COMMAND "${CMAKE_COMMAND}" -E tar cf "${zip}" --format=zip -- ${rel_files}
        WORKING_DIRECTORY "${src_dir}"
        DEPENDS ${abs_files}
        COMMENT "Zipping web UI from ${src_dir}"
        VERBATIM)

    juce_add_binary_data(${target}
        HEADER_NAME PhaseWebUIData.h
        NAMESPACE PhaseWebUIData
        SOURCES "${zip}")
    set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endfunction()
