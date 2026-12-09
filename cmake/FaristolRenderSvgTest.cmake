# Tests faristol-render-svg (src/RenderSvg.cpp). Run by ctest as faristol.render-svg:
#   cmake -DRENDER_SVG=<faristol-render-svg> -DFARISTOL_SOURCE_DIR=<src> -DFARISTOL_TEST_DIR=<scratch>
#         -P cmake/FaristolRenderSvgTest.cmake
# The app icon and the menu bar icon must fill their PNG at 1024 px and at 16 px, and a bad
# argument or a file that is not an SVG must fail.

foreach(required RENDER_SVG FARISTOL_SOURCE_DIR FARISTOL_TEST_DIR)
    if("${${required}}" STREQUAL "")
        message(FATAL_ERROR "FaristolRenderSvgTest.cmake needs -D${required}=<value>.")
    endif()
endforeach()
file(REMOVE_RECURSE "${FARISTOL_TEST_DIR}")
file(MAKE_DIRECTORY "${FARISTOL_TEST_DIR}")

# Renders SVG at SIZE and fails unless the art spans at least MIN_PERCENT of the width or the height.
function(expect_fills name svg size min_percent)
    set(png "${FARISTOL_TEST_DIR}/${name}-${size}.png")
    execute_process(COMMAND "${RENDER_SVG}" "${svg}" "${png}" ${size}
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT result EQUAL 0 OR NOT EXISTS "${png}")
        message(FATAL_ERROR "${name} at ${size} px: faristol-render-svg failed (${result}): ${error}")
    endif()
    if(NOT output MATCHES "^art ([0-9]+) ([0-9]+) ([0-9]+) ([0-9]+)")
        message(FATAL_ERROR "${name} at ${size} px: unexpected output '${output}'")
    endif()
    set(width ${CMAKE_MATCH_3})
    set(height ${CMAKE_MATCH_4})
    math(EXPR min "${size} * ${min_percent} / 100")
    if(width LESS min AND height LESS min)
        message(FATAL_ERROR "${name} at ${size} px: the art is ${width} x ${height} px, less than ${min} px")
    endif()
    message(STATUS "ok: ${name} at ${size} px fills ${width} x ${height} px")
endfunction()

expect_fills(app "${FARISTOL_SOURCE_DIR}/data/com.canpicasoft.faristol.svg" 1024 80)
expect_fills(app "${FARISTOL_SOURCE_DIR}/data/com.canpicasoft.faristol.svg" 16 80)
expect_fills(menubar "${FARISTOL_SOURCE_DIR}/data/macos/faristol-menubar.svg" 1024 80)
expect_fills(menubar "${FARISTOL_SOURCE_DIR}/data/macos/faristol-menubar.svg" 16 80)

# Runs faristol-render-svg with ARGN and fails unless it exits with EXPECTED.
function(expect_status expected)
    execute_process(COMMAND "${RENDER_SVG}" ${ARGN} RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    if(NOT result EQUAL expected)
        message(FATAL_ERROR "faristol-render-svg ${ARGN}: exit status ${result}, expected ${expected}")
    endif()
endfunction()
file(WRITE "${FARISTOL_TEST_DIR}/not-an-svg.svg" "not an SVG\n")
expect_status(2 "${FARISTOL_SOURCE_DIR}/data/macos/faristol-menubar.svg" "${FARISTOL_TEST_DIR}/x.png")
expect_status(2 "${FARISTOL_SOURCE_DIR}/data/macos/faristol-menubar.svg" "${FARISTOL_TEST_DIR}/x.png" 0)
expect_status(2 "${FARISTOL_SOURCE_DIR}/data/macos/faristol-menubar.svg" "${FARISTOL_TEST_DIR}/x.png" big)
expect_status(1 "${FARISTOL_TEST_DIR}/not-an-svg.svg" "${FARISTOL_TEST_DIR}/x.png" 16)
expect_status(1 "${FARISTOL_TEST_DIR}/missing.svg" "${FARISTOL_TEST_DIR}/x.png" 16)
