# Makes the macOS application icon (.icns) from the app SVG, so the SVG stays the only source.
#
# Script mode only, run at build time by the faristol target on macOS:
#   cmake -DSVG=<app.svg> -DOUTPUT=<faristol.icns> -DWORK_DIR=<dir>
#         -DSIPS=<sips> -DICONUTIL=<iconutil> -DRENDER_SVG=<faristol-render-svg>
#         -P FaristolMacIcon.cmake
#
# Renders the SVG to a 1024 px PNG with faristol-render-svg (src/RenderSvg.cpp), scales it to every
# size of an .iconset with sips, and packs the set with iconutil. qlmanage is not used: it draws the
# SVG at its own 64 px size in the corner of the 1024 px image.

foreach(required SVG OUTPUT WORK_DIR SIPS ICONUTIL RENDER_SVG)
    if("${${required}}" STREQUAL "")
        message(FATAL_ERROR "FaristolMacIcon.cmake needs -D${required}=<value>.")
    endif()
endforeach()

# Runs a command and stops the build when it fails.
function(faristol_icon_run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "Making the macOS icon failed (${result}): ${command}\n${output}")
    endif()
endfunction()

set(render_dir "${WORK_DIR}/render")
set(iconset "${WORK_DIR}/faristol.iconset")
file(REMOVE_RECURSE "${render_dir}" "${iconset}")
file(MAKE_DIRECTORY "${render_dir}" "${iconset}")

set(master "${render_dir}/icon-1024.png")
faristol_icon_run("${RENDER_SVG}" "${SVG}" "${master}" 1024)
if(NOT EXISTS "${master}")
    message(FATAL_ERROR "Making the macOS icon failed: ${SVG} was not rendered to ${master}.")
endif()

# The sizes iconutil expects in an .iconset: each base size at 1x and at 2x.
foreach(size 16 32 128 256 512)
    math(EXPR double "${size} * 2")
    faristol_icon_run("${SIPS}" -z ${size} ${size} "${master}" --out "${iconset}/icon_${size}x${size}.png")
    faristol_icon_run("${SIPS}" -z ${double} ${double} "${master}" --out "${iconset}/icon_${size}x${size}@2x.png")
endforeach()

file(REMOVE "${OUTPUT}")
faristol_icon_run("${ICONUTIL}" -c icns -o "${OUTPUT}" "${iconset}")
if(NOT EXISTS "${OUTPUT}")
    message(FATAL_ERROR "Making the macOS icon failed: iconutil did not write ${OUTPUT}.")
endif()
