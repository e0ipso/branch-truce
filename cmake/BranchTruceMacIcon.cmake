# Makes the macOS application icon (.icns) from the app SVG, so the SVG stays the only source.
#
# Script mode only, run at build time by the branch-truce target on macOS:
#   cmake -DSVG=<app.svg> -DOUTPUT=<branch-truce.icns> -DWORK_DIR=<dir>
#         -DSIPS=<sips> -DICONUTIL=<iconutil> [-DRSVG_CONVERT=<rsvg-convert>] [-DQLMANAGE=<qlmanage>]
#         -P BranchTruceMacIcon.cmake
#
# Renders the SVG to a 1024 px PNG with rsvg-convert, or with qlmanage when rsvg-convert is not
# given, scales it to every size of an .iconset with sips, and packs the set with iconutil.

foreach(required SVG OUTPUT WORK_DIR SIPS ICONUTIL)
    if("${${required}}" STREQUAL "")
        message(FATAL_ERROR "BranchTruceMacIcon.cmake needs -D${required}=<value>.")
    endif()
endforeach()
if("${RSVG_CONVERT}" STREQUAL "" AND "${QLMANAGE}" STREQUAL "")
    message(FATAL_ERROR "BranchTruceMacIcon.cmake needs -DRSVG_CONVERT=<path> or -DQLMANAGE=<path> to render the SVG.")
endif()

# Runs a command and stops the build when it fails.
function(branch_truce_icon_run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "Making the macOS icon failed (${result}): ${command}\n${output}")
    endif()
endfunction()

set(render_dir "${WORK_DIR}/render")
set(iconset "${WORK_DIR}/branch-truce.iconset")
file(REMOVE_RECURSE "${render_dir}" "${iconset}")
file(MAKE_DIRECTORY "${render_dir}" "${iconset}")

set(master "${render_dir}/icon-1024.png")
if(NOT "${RSVG_CONVERT}" STREQUAL "")
    branch_truce_icon_run("${RSVG_CONVERT}" --width 1024 --height 1024 --keep-aspect-ratio --output "${master}" "${SVG}")
else()
    # qlmanage writes <input file name>.png into the output directory.
    branch_truce_icon_run("${QLMANAGE}" -t -s 1024 -o "${render_dir}" "${SVG}")
    get_filename_component(svg_name "${SVG}" NAME)
    file(RENAME "${render_dir}/${svg_name}.png" "${master}")
endif()
if(NOT EXISTS "${master}")
    message(FATAL_ERROR "Making the macOS icon failed: ${SVG} was not rendered to ${master}.")
endif()

# The sizes iconutil expects in an .iconset: each base size at 1x and at 2x.
foreach(size 16 32 128 256 512)
    math(EXPR double "${size} * 2")
    branch_truce_icon_run("${SIPS}" -z ${size} ${size} "${master}" --out "${iconset}/icon_${size}x${size}.png")
    branch_truce_icon_run("${SIPS}" -z ${double} ${double} "${master}" --out "${iconset}/icon_${size}x${size}@2x.png")
endforeach()

file(REMOVE "${OUTPUT}")
branch_truce_icon_run("${ICONUTIL}" -c icns -o "${OUTPUT}" "${iconset}")
if(NOT EXISTS "${OUTPUT}")
    message(FATAL_ERROR "Making the macOS icon failed: iconutil did not write ${OUTPUT}.")
endif()
