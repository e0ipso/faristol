# Tests cmake/FaristolVersion.cmake and the configured build (JOPL-0222). Run by ctest as faristol.version:
#   cmake -DFARISTOL_SOURCE_DIR=<src> -DFARISTOL_BINARY_DIR=<build> -DFARISTOL_TEST_DIR=<scratch>
#         -DFARISTOL_BUILT_VERSION=<version> -DFARISTOL_OVERRIDE=<FARISTOL_VERSION> -DFARISTOL_METAINFO=<built metainfo> -P cmake/FaristolVersionTest.cmake
# A failing case calls the module in a child cmake -P with FARISTOL_CASE set, since FATAL_ERROR
# ends the script that raises it.
cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/FaristolVersion.cmake")

if(DEFINED FARISTOL_CASE)
    if(FARISTOL_CASE STREQUAL "resolve")
        faristol_resolve_version(version PACKAGE_JSON "${FARISTOL_CASE_FILE}" OVERRIDE "${FARISTOL_CASE_OVERRIDE}")
    elseif(FARISTOL_CASE STREQUAL "metainfo")
        faristol_write_metainfo(INPUT "${FARISTOL_CASE_FILE}" OUTPUT "${FARISTOL_CASE_FILE}.out" VERSION "${FARISTOL_CASE_OVERRIDE}")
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
    execute_process(COMMAND "${CMAKE_COMMAND}" -DFARISTOL_CASE=${case} "-DFARISTOL_CASE_FILE=${file}"
        "-DFARISTOL_CASE_OVERRIDE=${override}" -P "${CMAKE_CURRENT_LIST_FILE}"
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

set(dir "${FARISTOL_TEST_DIR}")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}")

# Version resolution.
file(WRITE "${dir}/package.json" "{\"name\": \"x\", \"version\": \"1.4.2\"}")
faristol_resolve_version(version PACKAGE_JSON "${dir}/package.json")
check("package.json gives the version" version STREQUAL "1.4.2")
faristol_resolve_version(version PACKAGE_JSON "${dir}/missing.json" OVERRIDE "2.0.0-rc.1")
check("FARISTOL_VERSION overrides package.json" version STREQUAL "2.0.0-rc.1")
faristol_version_core(core "2.0.0-rc.1+build.5")
check("the project version drops pre-release and build parts" core STREQUAL "2.0.0")
expect_failure("a missing package.json fails" resolve "${dir}/missing.json" "" "Cannot read the Faristol version")
file(WRITE "${dir}/noversion.json" "{\"name\": \"x\"}")
expect_failure("a package.json without a version fails" resolve "${dir}/noversion.json" "" "Cannot read \"version\"")
file(WRITE "${dir}/bad.json" "{\"version\": \"1.4\"}")
expect_failure("a version that is not semantic fails" resolve "${dir}/bad.json" "" "is not a semantic version")
expect_failure("an override that is not semantic fails" resolve "${dir}/package.json" "v1.4.2" "is not a semantic version")

# The AppStream release entry.
file(WRITE "${dir}/in.xml" "<?xml version=\"1.0\"?>\n<component>\n  <id>x</id>\n</component>\n")
faristol_write_metainfo(INPUT "${dir}/in.xml" OUTPUT "${dir}/out.xml" VERSION "1.4.2" DATE "2026-12-03")
file(READ "${dir}/out.xml" out)
check("the AppStream file lists the release"
    out STREQUAL "<?xml version=\"1.0\"?>\n<component>\n  <id>x</id>\n  <releases>\n    <release version=\"1.4.2\" date=\"2026-12-03\"/>\n  </releases>\n</component>\n")
file(WRITE "${dir}/listed.xml" "<component>\n  <releases/>\n</component>\n")
expect_failure("a source file with its own releases fails" metainfo "${dir}/listed.xml" "1.4.2" "must not list releases")
expect_failure("a release version that is not semantic fails" metainfo "${dir}/in.xml" "next" "is not a semantic version")

# The configured build.
if(DEFINED FARISTOL_BUILT_VERSION)
    faristol_resolve_version(expected PACKAGE_JSON "${FARISTOL_SOURCE_DIR}/package.json" OVERRIDE "${FARISTOL_OVERRIDE}")
    check("the build uses the FARISTOL_VERSION or package.json version ${expected}" FARISTOL_BUILT_VERSION STREQUAL expected)
    file(READ "${FARISTOL_METAINFO}" built)
    string(FIND "${built}" "<release version=\"${FARISTOL_BUILT_VERSION}\" date=\"" found)
    check("the built AppStream file lists ${FARISTOL_BUILT_VERSION}" NOT found EQUAL -1)
    # The compilation database shows the definition main.cpp passes to applicationVersion. Only
    # builds with CMAKE_EXPORT_COMPILE_COMMANDS, such as the dev preset, write one.
    if(EXISTS "${FARISTOL_BINARY_DIR}/compile_commands.json")
        file(READ "${FARISTOL_BINARY_DIR}/compile_commands.json" commands)
        # Drop the shell and JSON quoting around the definition's value.
        string(REGEX REPLACE "[\\\"]" "" commands "${commands}")
        string(FIND "${commands}" "-DFARISTOL_VERSION_STRING=${FARISTOL_BUILT_VERSION} " found)
        check("the app is compiled with applicationVersion ${FARISTOL_BUILT_VERSION}" NOT found EQUAL -1)
    else()
        message(STATUS "skip - no compile_commands.json to show the applicationVersion definition")
    endif()
endif()

file(REMOVE_RECURSE "${dir}")
if(failures GREATER 0)
    message(FATAL_ERROR "${failures} version test(s) failed")
endif()
message(STATUS "all version tests passed")
