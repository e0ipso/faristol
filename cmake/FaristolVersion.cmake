# The Faristol version, read from the root package.json that semantic-release updates.
#
# Works in project mode and in script mode (cmake -P), so cmake/FaristolVersionTest.cmake can call
# these functions without configuring the project.

# An empty OVERRIDE keeps its empty value in cmake_parse_arguments.
if(POLICY CMP0174)
    cmake_policy(SET CMP0174 NEW)
endif()

# MAJOR.MINOR.PATCH with optional pre-release and build parts, as semantic-release writes them.
set(FARISTOL_SEMVER_REGEX
    "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)(-[0-9A-Za-z.-]+)?(\\+[0-9A-Za-z.-]+)?$")

# faristol_resolve_version(<out-var> PACKAGE_JSON <path> [OVERRIDE <version>])
#
# Sets <out-var> to OVERRIDE when it is not empty, otherwise to the "version" field of
# PACKAGE_JSON. Fails on a missing file or field, or on a value that is not a semantic version.
function(faristol_resolve_version out_var)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "PACKAGE_JSON;OVERRIDE" "")
    if(NOT "${ARG_OVERRIDE}" STREQUAL "")
        set(version "${ARG_OVERRIDE}")
        set(origin "FARISTOL_VERSION")
    else()
        if(NOT EXISTS "${ARG_PACKAGE_JSON}")
            message(FATAL_ERROR "Cannot read the Faristol version: ${ARG_PACKAGE_JSON} does not exist. "
                "Pass -DFARISTOL_VERSION=<version> to build outside the Faristol checkout.")
        endif()
        file(READ "${ARG_PACKAGE_JSON}" package_json)
        string(JSON version ERROR_VARIABLE json_error GET "${package_json}" version)
        if(json_error)
            message(FATAL_ERROR "Cannot read \"version\" from ${ARG_PACKAGE_JSON}: ${json_error}")
        endif()
        set(origin "${ARG_PACKAGE_JSON}")
    endif()
    if(NOT version MATCHES "${FARISTOL_SEMVER_REGEX}")
        message(FATAL_ERROR "\"${version}\" from ${origin} is not a semantic version (MAJOR.MINOR.PATCH).")
    endif()
    set(${out_var} "${version}" PARENT_SCOPE)
endfunction()

# faristol_version_core(<out-var> <version>)
#
# Sets <out-var> to the MAJOR.MINOR.PATCH part, which project(VERSION) accepts.
function(faristol_version_core out_var version)
    if(NOT version MATCHES "${FARISTOL_SEMVER_REGEX}")
        message(FATAL_ERROR "\"${version}\" is not a semantic version.")
    endif()
    set(${out_var} "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}" PARENT_SCOPE)
endfunction()

# faristol_write_metainfo(INPUT <path> OUTPUT <path> VERSION <version> [DATE <YYYY-MM-DD>])
#
# Writes INPUT to OUTPUT with a <releases> element that names VERSION. INPUT must have no
# <releases> element of its own. DATE defaults to today in UTC, or to SOURCE_DATE_EPOCH when
# that is set, so a reproducible build gets a fixed date.
function(faristol_write_metainfo)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "INPUT;OUTPUT;VERSION;DATE" "")
    if(NOT ARG_VERSION MATCHES "${FARISTOL_SEMVER_REGEX}")
        message(FATAL_ERROR "\"${ARG_VERSION}\" is not a semantic version.")
    endif()
    set(date "${ARG_DATE}")
    if(date STREQUAL "")
        string(TIMESTAMP date "%Y-%m-%d" UTC)
    elseif(NOT date MATCHES "^[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]$")
        message(FATAL_ERROR "\"${date}\" is not a YYYY-MM-DD release date.")
    endif()
    file(READ "${ARG_INPUT}" metainfo)
    if(metainfo MATCHES "<releases")
        message(FATAL_ERROR "${ARG_INPUT} must not list releases: the build adds the current one.")
    endif()
    string(FIND "${metainfo}" "</component>" end)
    string(FIND "${metainfo}" "</component>" last REVERSE)
    if(end EQUAL -1 OR NOT end EQUAL last)
        message(FATAL_ERROR "${ARG_INPUT} must close exactly one <component>.")
    endif()
    string(REPLACE "</component>"
        "  <releases>\n    <release version=\"${ARG_VERSION}\" date=\"${date}\"/>\n  </releases>\n</component>"
        metainfo "${metainfo}")
    # Rewrite OUTPUT only when it changes, so an unchanged configure installs nothing new.
    file(WRITE "${ARG_OUTPUT}.new" "${metainfo}")
    file(COPY_FILE "${ARG_OUTPUT}.new" "${ARG_OUTPUT}" ONLY_IF_DIFFERENT)
    file(REMOVE "${ARG_OUTPUT}.new")
endfunction()
