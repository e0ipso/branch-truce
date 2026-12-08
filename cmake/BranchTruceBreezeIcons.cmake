# The Breeze icons that a non-Linux build compiles in, since those systems have no freedesktop icon
# theme. Linux uses the system theme. src/app/CMakeLists.txt makes the resource; the staging is
# tested by tooling.breeze-icon-staging (tests/tools/BreezeIconStagingTests.cmake).

# Sets <out_var> to the Breeze icon theme directory. BRANCH_TRUCE_BREEZE_ICONS_DIR wins when set.
# Otherwise packaging/macos/breeze-icons.sh downloads the pinned release into <download_dir>; it
# runs again only when the script changes. A download or checksum failure fails the configure.
function(branch_truce_breeze_icons_dir out_var download_dir)
    set(BRANCH_TRUCE_BREEZE_ICONS_DIR "" CACHE PATH
        "Breeze icon theme directory to bundle; empty downloads the pinned release")
    if(BRANCH_TRUCE_BREEZE_ICONS_DIR)
        set(${out_var} "${BRANCH_TRUCE_BREEZE_ICONS_DIR}" PARENT_SCOPE)
        return()
    endif()
    set(script "${PROJECT_SOURCE_DIR}/packaging/macos/breeze-icons.sh")
    file(SHA256 "${script}" script_hash)
    if(NOT script_hash STREQUAL _BRANCH_TRUCE_BREEZE_SCRIPT_HASH
            OR NOT EXISTS "${_BRANCH_TRUCE_BREEZE_DOWNLOADED_DIR}/index.theme")
        find_program(BRANCH_TRUCE_BASH bash REQUIRED)
        message(STATUS "Getting the Breeze icon theme with ${script}")
        execute_process(COMMAND "${BRANCH_TRUCE_BASH}" "${script}" "${download_dir}"
            RESULT_VARIABLE status OUTPUT_VARIABLE icons_dir ERROR_VARIABLE errors
            OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT status EQUAL 0)
            message(FATAL_ERROR "Cannot get the Breeze icon theme (${script}, exit ${status}):\n${errors}")
        endif()
        set(_BRANCH_TRUCE_BREEZE_DOWNLOADED_DIR "${icons_dir}" CACHE INTERNAL "")
        set(_BRANCH_TRUCE_BREEZE_SCRIPT_HASH "${script_hash}" CACHE INTERNAL "")
    endif()
    set(${out_var} "${_BRANCH_TRUCE_BREEZE_DOWNLOADED_DIR}" PARENT_SCOPE)
endfunction()

# Copies index.theme and every <category>/<size>/<name>.svg of the icons named in NAMES_FILE from
# the Breeze theme in ICONS_DIR to OUTPUT_DIR, in the same layout. NAMES_FILE has the rows that
# tests/app/CollectIconNames.cmake writes, "<name><TAB><file>:<line>". A linked icon becomes a file
# with the content it links to. The scaled <size>@<n>x directories are left out: they link to the
# base sizes, and SVG icons scale. Sets <out_var> to the copied files. Fails when the theme or a
# named icon is missing.
function(branch_truce_stage_breeze_icons out_var)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "NAMES_FILE;ICONS_DIR;OUTPUT_DIR" "")
    if(NOT EXISTS "${arg_ICONS_DIR}/index.theme")
        message(FATAL_ERROR "No Breeze icon theme (index.theme) in \"${arg_ICONS_DIR}\". Set "
            "BRANCH_TRUCE_BREEZE_ICONS_DIR to a Breeze icons directory, or leave it empty to download one.")
    endif()
    file(STRINGS "${arg_NAMES_FILE}" rows)
    set(sources "${arg_ICONS_DIR}/index.theme")
    set(seen "")
    foreach(row IN LISTS rows)
        string(REGEX REPLACE "\t.*" "" name "${row}")
        if(name IN_LIST seen)
            continue()
        endif()
        list(APPEND seen "${name}")
        file(GLOB icon_files LIST_DIRECTORIES false "${arg_ICONS_DIR}/*/*/${name}.svg")
        list(FILTER icon_files EXCLUDE REGEX "@[0-9]+x/[^/]*$")
        if(NOT icon_files)
            string(REPLACE "\t" " at " where "${row}")
            message(FATAL_ERROR "The icon ${where} is not in the Breeze icon theme at ${arg_ICONS_DIR}.")
        endif()
        list(APPEND sources ${icon_files})
    endforeach()
    set(files "")
    foreach(source IN LISTS sources)
        file(RELATIVE_PATH path "${arg_ICONS_DIR}" "${source}")
        set(copy "${arg_OUTPUT_DIR}/${path}")
        cmake_path(GET copy PARENT_PATH copy_dir)
        file(MAKE_DIRECTORY "${copy_dir}")
        file(COPY_FILE "${source}" "${copy}" ONLY_IF_DIFFERENT)
        list(APPEND files "${copy}")
    endforeach()
    set(${out_var} "${files}" PARENT_SCOPE)
endfunction()
