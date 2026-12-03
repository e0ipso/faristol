# Tests cmake/FolioVersion.cmake and the configured build (JOPL-0222). Run by ctest as folio.version:
#   cmake -DFOLIO_SOURCE_DIR=<src> -DFOLIO_BINARY_DIR=<build> -DFOLIO_TEST_DIR=<scratch>
#         -DFOLIO_BUILT_VERSION=<version> -DFOLIO_OVERRIDE=<FOLIO_VERSION> -DFOLIO_METAINFO=<built metainfo> -P cmake/FolioVersionTest.cmake
# A failing case calls the module in a child cmake -P with FOLIO_CASE set, since FATAL_ERROR
# ends the script that raises it.
cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/FolioVersion.cmake")

if(DEFINED FOLIO_CASE)
    if(FOLIO_CASE STREQUAL "resolve")
        folio_resolve_version(version PACKAGE_JSON "${FOLIO_CASE_FILE}" OVERRIDE "${FOLIO_CASE_OVERRIDE}")
    elseif(FOLIO_CASE STREQUAL "metainfo")
        folio_write_metainfo(INPUT "${FOLIO_CASE_FILE}" OUTPUT "${FOLIO_CASE_FILE}.out" VERSION "${FOLIO_CASE_OVERRIDE}")
    endif()
    return()
endif()

set(failures 0)
function(check name)
    if(${ARGN})
        message(STATUS "ok - ${name}")
    else()
        message(STATUS "not ok - ${name}")
        math(EXPR failures "${failures} + 1")
        set(failures ${failures} PARENT_SCOPE)
    endif()
endfunction()

# Runs a failing case and checks its exit status and message.
function(expect_failure name case file override message)
    execute_process(COMMAND "${CMAKE_COMMAND}" -DFOLIO_CASE=${case} "-DFOLIO_CASE_FILE=${file}"
        "-DFOLIO_CASE_OVERRIDE=${override}" -P "${CMAKE_CURRENT_LIST_FILE}"
        RESULT_VARIABLE status ERROR_VARIABLE err OUTPUT_QUIET)
    # CMake wraps long messages, so compare with single spaces.
    string(REGEX REPLACE "[ \n]+" " " err "${err}")
    string(FIND "${err}" "${message}" found)
    if(NOT status EQUAL 0 AND NOT found EQUAL -1)
        message(STATUS "ok - ${name}")
    else()
        message(STATUS "not ok - ${name} (exit ${status})\n${err}")
        math(EXPR failures "${failures} + 1")
        set(failures ${failures} PARENT_SCOPE)
    endif()
endfunction()

set(dir "${FOLIO_TEST_DIR}")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}")

# Version resolution.
file(WRITE "${dir}/package.json" "{\"name\": \"x\", \"version\": \"1.4.2\"}")
folio_resolve_version(version PACKAGE_JSON "${dir}/package.json")
check("package.json gives the version" version STREQUAL "1.4.2")
folio_resolve_version(version PACKAGE_JSON "${dir}/missing.json" OVERRIDE "2.0.0-rc.1")
check("FOLIO_VERSION overrides package.json" version STREQUAL "2.0.0-rc.1")
folio_version_core(core "2.0.0-rc.1+build.5")
check("the project version drops pre-release and build parts" core STREQUAL "2.0.0")
expect_failure("a missing package.json fails" resolve "${dir}/missing.json" "" "Cannot read the Folio version")
file(WRITE "${dir}/noversion.json" "{\"name\": \"x\"}")
expect_failure("a package.json without a version fails" resolve "${dir}/noversion.json" "" "Cannot read \"version\"")
file(WRITE "${dir}/bad.json" "{\"version\": \"1.4\"}")
expect_failure("a version that is not semantic fails" resolve "${dir}/bad.json" "" "is not a semantic version")
expect_failure("an override that is not semantic fails" resolve "${dir}/package.json" "v1.4.2" "is not a semantic version")

# The AppStream release entry.
file(WRITE "${dir}/in.xml" "<?xml version=\"1.0\"?>\n<component>\n  <id>x</id>\n</component>\n")
folio_write_metainfo(INPUT "${dir}/in.xml" OUTPUT "${dir}/out.xml" VERSION "1.4.2" DATE "2026-12-03")
file(READ "${dir}/out.xml" out)
check("the AppStream file lists the release"
    out STREQUAL "<?xml version=\"1.0\"?>\n<component>\n  <id>x</id>\n  <releases>\n    <release version=\"1.4.2\" date=\"2026-12-03\"/>\n  </releases>\n</component>\n")
file(WRITE "${dir}/listed.xml" "<component>\n  <releases/>\n</component>\n")
expect_failure("a source file with its own releases fails" metainfo "${dir}/listed.xml" "1.4.2" "must not list releases")
expect_failure("a release version that is not semantic fails" metainfo "${dir}/in.xml" "next" "is not a semantic version")

# The configured build.
if(DEFINED FOLIO_BUILT_VERSION)
    folio_resolve_version(expected PACKAGE_JSON "${FOLIO_SOURCE_DIR}/package.json" OVERRIDE "${FOLIO_OVERRIDE}")
    check("the build uses the FOLIO_VERSION or package.json version ${expected}" FOLIO_BUILT_VERSION STREQUAL expected)
    file(READ "${FOLIO_METAINFO}" built)
    string(FIND "${built}" "<release version=\"${FOLIO_BUILT_VERSION}\" date=\"" found)
    check("the built AppStream file lists ${FOLIO_BUILT_VERSION}" NOT found EQUAL -1)
    # The compilation database shows the definition main.cpp passes to applicationVersion. Only
    # builds with CMAKE_EXPORT_COMPILE_COMMANDS, such as the dev preset, write one.
    if(EXISTS "${FOLIO_BINARY_DIR}/compile_commands.json")
        file(READ "${FOLIO_BINARY_DIR}/compile_commands.json" commands)
        # Drop the shell and JSON quoting around the definition's value.
        string(REGEX REPLACE "[\\\"]" "" commands "${commands}")
        string(FIND "${commands}" "-DFOLIO_VERSION_STRING=${FOLIO_BUILT_VERSION} " found)
        check("the app is compiled with applicationVersion ${FOLIO_BUILT_VERSION}" NOT found EQUAL -1)
    else()
        message(STATUS "skip - no compile_commands.json to show the applicationVersion definition")
    endif()
endif()

file(REMOVE_RECURSE "${dir}")
if(failures GREATER 0)
    message(FATAL_ERROR "${failures} version test(s) failed")
endif()
message(STATUS "all version tests passed")
