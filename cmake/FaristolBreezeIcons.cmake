# The Breeze icons that builds without a freedesktop icon theme (macOS) compile into the app, listed
# in data/macos/breeze-icons.txt. Linux uses the system icon theme. Tested by faristol.breeze-icons
# (cmake/FaristolBreezeIconsTest.cmake).

# Sets the FARISTOL_BREEZE_ICONS_DIR cache variable to share/icons/breeze in the first prefix that has
# it (the Craft root on macOS), unless it is set already.
function(faristol_find_breeze_icons)
    find_path(FARISTOL_BREEZE_ICONS_DIR index.theme
        PATHS ${CMAKE_PREFIX_PATH} ENV CMAKE_PREFIX_PATH ${CMAKE_SYSTEM_PREFIX_PATH}
        PATH_SUFFIXES share/icons/breeze
        NO_DEFAULT_PATH
        DOC "Breeze icon theme directory that the bundled icons come from"
    )
endfunction()

# Sets <out_var> to the icon names in <list_file>: one name per line, without duplicates. Lines that
# start with "#" are comments.
function(faristol_read_icon_list out_var list_file)
    file(STRINGS "${list_file}" lines)
    set(names "")
    foreach(line IN LISTS lines)
        string(STRIP "${line}" line)
        if(line STREQUAL "" OR line MATCHES "^#")
            continue()
        endif()
        if(NOT line MATCHES "^[a-z0-9][a-z0-9.+_-]*$")
            message(FATAL_ERROR "\"${line}\" in ${list_file} is not an icon name.")
        endif()
        list(APPEND names "${line}")
    endforeach()
    list(REMOVE_DUPLICATES names)
    set(${out_var} "${names}" PARENT_SCOPE)
endfunction()

# Copies index.theme and every <category>/<size>/<name>.svg of the icons in LIST from the Breeze theme
# in ICONS_DIR to OUTPUT_DIR, in the same layout. A linked icon becomes a file with the content it
# links to. The scaled <size>@<n>x directories are left out: they link to the base sizes, and SVG
# icons scale. Sets <out_var> to the copied files. Fails when the theme or a listed icon is missing.
function(faristol_stage_breeze_icons out_var)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "LIST;ICONS_DIR;OUTPUT_DIR" "")
    if(NOT EXISTS "${arg_ICONS_DIR}/index.theme")
        message(FATAL_ERROR "No Breeze icon theme (index.theme) in \"${arg_ICONS_DIR}\". Set FARISTOL_BREEZE_ICONS_DIR "
            "to the Breeze icons directory, share/icons/breeze in the Craft root.")
    endif()
    faristol_read_icon_list(names "${arg_LIST}")
    set(sources "${arg_ICONS_DIR}/index.theme")
    foreach(name IN LISTS names)
        file(GLOB icon_files LIST_DIRECTORIES false "${arg_ICONS_DIR}/*/*/${name}.svg")
        list(FILTER icon_files EXCLUDE REGEX "@[0-9]+x/[^/]*$")
        if(NOT icon_files)
            message(FATAL_ERROR "The icon \"${name}\" in ${arg_LIST} is not in the Breeze icon theme at "
                "${arg_ICONS_DIR}. Take it off the list, or set FARISTOL_BREEZE_ICONS_DIR to a Breeze theme that has it.")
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
