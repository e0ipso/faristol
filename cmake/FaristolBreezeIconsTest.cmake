# Tests cmake/FaristolBreezeIcons.cmake and data/macos/breeze-icons.txt. Run by ctest as faristol.breeze-icons:
#   cmake -DFARISTOL_SOURCE_DIR=<src> -DFARISTOL_TEST_DIR=<scratch> [-DFARISTOL_BREEZE_ICONS_DIR=<breeze>]
#         -P cmake/FaristolBreezeIconsTest.cmake
# With FARISTOL_BREEZE_ICONS_DIR, every listed icon must also be in that Breeze theme.
# A failing case calls the module in a child cmake -P with FARISTOL_CASE set, since FATAL_ERROR
# ends the script that raises it.
cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/FaristolBreezeIcons.cmake")

if(DEFINED FARISTOL_CASE)
    faristol_stage_breeze_icons(files LIST "${FARISTOL_CASE_LIST}" ICONS_DIR "${FARISTOL_CASE_ICONS}"
        OUTPUT_DIR "${FARISTOL_CASE_OUTPUT}")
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

# Stages a failing case and checks its exit status and message.
function(expect_failure name list icons message)
    execute_process(COMMAND "${CMAKE_COMMAND}" -DFARISTOL_CASE=stage "-DFARISTOL_CASE_LIST=${list}"
        "-DFARISTOL_CASE_ICONS=${icons}" "-DFARISTOL_CASE_OUTPUT=${dir}/failed" -P "${CMAKE_CURRENT_LIST_FILE}"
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

# The icon names that QML files ask for: string literals in icon bindings (icon.name, iconName,
# <name>Icon, fallback) and in themedIcon(), iconFor() and icon() calls, ternary continuation lines
# included, and Kirigami Icon sources. Literals compared with == or != are values, not icon names.
function(faristol_qml_icon_names out_var)
    set(names "")
    foreach(qml_file IN LISTS ARGN)
        file(READ "${qml_file}" text)
        # Characters that CMake lists treat specially.
        string(REPLACE ";" "\n" text "${text}")
        string(REPLACE "[" " " text "${text}")
        string(REPLACE "]" " " text "${text}")
        string(REPLACE "\\" " " text "${text}")
        set(continued "[^\n]*(\n[ \t]*[:?][^\n]*)*")
        string(REGEX MATCHALL "([A-Za-z]*[iI]con(\\.name|Name)?|fallback)[ \t]*:${continued}" bindings "${text}")
        string(REGEX MATCHALL "(themedIcon|iconFor|icon)\\([^)]*" calls "${text}")
        string(REGEX MATCHALL "K\\.Icon[ \t]*{[^}]*" blocks "${text}")
        set(sources "")
        foreach(block IN LISTS blocks)
            string(REGEX MATCHALL "source[ \t]*:${continued}" block_sources "${block}")
            list(APPEND sources ${block_sources})
        endforeach()
        foreach(expression IN LISTS bindings calls sources)
            string(REGEX REPLACE "[=!]=+[ \t]*\"[^\"]*\"" "" expression "${expression}")
            string(REGEX MATCHALL "\"[a-z][a-z0-9.+_-]*\"" literals "${expression}")
            string(REPLACE "\"" "" literals "${literals}")
            list(APPEND names ${literals})
        endforeach()
    endforeach()
    list(REMOVE_DUPLICATES names)
    set(${out_var} "${names}" PARENT_SCOPE)
endfunction()

# The first listed name that Qt finds for `name`: the name itself, or the name with trailing
# "-<part>" segments taken off, as QIcon::fromTheme falls back. Empty when there is none.
function(faristol_listed_icon out_var name listed)
    while(TRUE)
        if(name IN_LIST listed)
            set(${out_var} "${name}" PARENT_SCOPE)
            return()
        endif()
        string(FIND "${name}" "-" dash REVERSE)
        if(dash EQUAL -1)
            set(${out_var} "" PARENT_SCOPE)
            return()
        endif()
        string(SUBSTRING "${name}" 0 ${dash} name)
    endwhile()
endfunction()

function(relative_paths out_var base)
    set(paths "")
    foreach(path IN LISTS ARGN)
        file(RELATIVE_PATH path "${base}" "${path}")
        list(APPEND paths "${path}")
    endforeach()
    list(SORT paths)
    list(JOIN paths "," paths)
    set(${out_var} "${paths}" PARENT_SCOPE)
endfunction()

set(dir "${FARISTOL_TEST_DIR}")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}")

# A small theme laid out as Breeze is: sizes per category, a symbolic directory, a scaled
# directory that links to its base size, and an icon that links to another.
set(theme "${dir}/theme")
file(WRITE "${theme}/index.theme" "[Icon Theme]\nName=Test\n")
file(WRITE "${theme}/actions/16/edit-copy.svg" "copy 16")
file(WRITE "${theme}/actions/22/edit-copy.svg" "copy 22")
file(WRITE "${theme}/actions/symbolic/go-next-symbolic.svg" "next")
file(CREATE_LINK "16" "${theme}/actions/16@2x" SYMBOLIC)
file(WRITE "${theme}/places/16/folder.svg" "folder 16")
file(CREATE_LINK "folder.svg" "${theme}/places/16/folder-open.svg" SYMBOLIC)
file(WRITE "${dir}/icons.txt" "# A comment line.\n\nedit-copy\n  folder-open  \ngo-next-symbolic\nedit-copy\n")

# The list.
faristol_read_icon_list(names "${dir}/icons.txt")
list(JOIN names "," names)
check("the list gives each icon name once, without comments, blank lines or spaces"
    names STREQUAL "edit-copy,folder-open,go-next-symbolic")

# Staging.
set(out "${dir}/out")
faristol_stage_breeze_icons(files LIST "${dir}/icons.txt" ICONS_DIR "${theme}" OUTPUT_DIR "${out}")
relative_paths(staged "${out}" ${files})
check("index.theme and every size of each listed icon keep the theme layout, without scaled directories"
    staged STREQUAL "actions/16/edit-copy.svg,actions/22/edit-copy.svg,actions/symbolic/go-next-symbolic.svg,index.theme,places/16/folder-open.svg")
file(READ "${out}/places/16/folder-open.svg" linked)
check("a linked icon is a file with the content it links to"
    NOT IS_SYMLINK "${out}/places/16/folder-open.svg" AND linked STREQUAL "folder 16")
file(WRITE "${dir}/missing.txt" "edit-copy\nno-such-icon\n")
expect_failure("a listed icon that the theme lacks fails" "${dir}/missing.txt" "${theme}"
    "The icon \"no-such-icon\" in ${dir}/missing.txt is not in the Breeze icon theme at ${theme}")
expect_failure("a directory without index.theme fails" "${dir}/icons.txt" "${theme}/actions"
    "No Breeze icon theme (index.theme) in \"${theme}/actions\"")
file(WRITE "${dir}/path.txt" "../../index\n")
expect_failure("a line that is not an icon name fails" "${dir}/path.txt" "${theme}"
    "\"../../index\" in ${dir}/path.txt is not an icon name")

# The QML icon names.
file(WRITE "${dir}/Fixture.qml" [=[
Item {
    icon.name: open ? "x-open"
        : "x-closed"
    property string copyIcon: "x-copy"
    C.Button { icon.name: page.themedIcon(kind === "x-kind" ? "x-word" : "x-text"); text: "x-label" }
    K.Icon {
        objectName: "x-object"
        source: "x-source"
    }
    K.Icon {source:tree.icon(state !== "x-state" ? "x-call" : "")}
    Image { source: "x-image" }
}
]=])
faristol_qml_icon_names(names "${dir}/Fixture.qml")
list(SORT names)
list(JOIN names "," names)
check("QML icon names come from icon bindings, icon calls and Kirigami Icon sources, not from compared values or other properties"
    names STREQUAL "x-call,x-closed,x-copy,x-open,x-source,x-text,x-word")
faristol_listed_icon(found "folder-home" "edit-copy;folder")
check("an icon name falls back to a listed name without its last parts" found STREQUAL "folder")
faristol_listed_icon(found "go-up" "go-down;edit")
check("an icon name with no listed fallback finds nothing" NOT found)

# The committed list covers the icons that src/*.qml asks for. A name that Breeze lacks may fall
# back to a listed name, as it does on Linux.
set(list_file "${FARISTOL_SOURCE_DIR}/data/macos/breeze-icons.txt")
faristol_read_icon_list(listed "${list_file}")
file(GLOB qml_files "${FARISTOL_SOURCE_DIR}/src/*.qml")
faristol_qml_icon_names(used ${qml_files})
set(unlisted "")
foreach(name IN LISTS used)
    faristol_listed_icon(found "${name}" "${listed}")
    if(NOT name IN_LIST listed AND FARISTOL_BREEZE_ICONS_DIR)
        file(GLOB in_breeze "${FARISTOL_BREEZE_ICONS_DIR}/*/*/${name}.svg")
        if(in_breeze)
            set(found "")
        endif()
    endif()
    if(found STREQUAL "")
        list(APPEND unlisted "${name}")
    endif()
endforeach()
list(LENGTH used used_count)
check("data/macos/breeze-icons.txt lists the ${used_count} icons that src/*.qml asks for (missing: ${unlisted})"
    used_count GREATER 50 AND NOT unlisted)

# Every listed icon is in the Breeze theme that a build would bundle.
if(FARISTOL_BREEZE_ICONS_DIR)
    faristol_stage_breeze_icons(files LIST "${list_file}" ICONS_DIR "${FARISTOL_BREEZE_ICONS_DIR}"
        OUTPUT_DIR "${dir}/breeze")
    list(LENGTH files file_count)
    check("each listed icon is in ${FARISTOL_BREEZE_ICONS_DIR} (${file_count} files)" file_count GREATER 1)
else()
    message(STATUS "skip - no Breeze icon theme found; set FARISTOL_BREEZE_ICONS_DIR to check the list against one")
endif()

if(failures GREATER 0)
    message(FATAL_ERROR "${failures} check(s) failed")
endif()
