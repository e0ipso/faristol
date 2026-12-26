cmake_minimum_required(VERSION 3.25)

# The version comes from the root package.json, which semantic-release updates. Builds outside
# the checkout, or for a release that is not committed yet, pass -DFARISTOL_VERSION=<version>.
include("${CMAKE_CURRENT_LIST_DIR}/cmake/FaristolVersion.cmake")
set(FARISTOL_VERSION "" CACHE STRING "Faristol release version; empty reads the root package.json")
set(FARISTOL_PACKAGE_JSON "${CMAKE_CURRENT_LIST_DIR}/package.json" CACHE FILEPATH "package.json that gives the default version")
faristol_resolve_version(FARISTOL_RESOLVED_VERSION PACKAGE_JSON "${FARISTOL_PACKAGE_JSON}" OVERRIDE "${FARISTOL_VERSION}")
faristol_version_core(faristol_version_core "${FARISTOL_RESOLVED_VERSION}")
if(FARISTOL_VERSION STREQUAL "")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FARISTOL_PACKAGE_JSON}")
endif()

project(Faristol VERSION ${faristol_version_core} LANGUAGES CXX)
# src/AppNap.mm, the project's Objective-C++ source, holds off App Nap on macOS (issue #40). The
# language is enabled here, above src/ and tests/, which both have targets that link it.
if(APPLE)
    enable_language(OBJCXX)
endif()

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs6)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(CTest)
include(KDEClangFormat)
include(ECMFindQmlModule)
include(FeatureSummary)
# Every C++ source, as the declared clang-format check reads them.
file(GLOB faristol_format_files CONFIGURE_DEPENDS src/*.h src/*.cpp tests/*.cpp tests/bench/*.cpp)
kde_clang_format(${faristol_format_files})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.10 REQUIRED COMPONENTS Widgets Quick QuickControls2 Network HttpServer Sql)
# The session bus carries the KDE icon theme notification. Linux builds require it; macOS has none.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Qt6 6.10 REQUIRED COMPONENTS DBus)
else()
    find_package(Qt6 6.10 QUIET OPTIONAL_COMPONENTS DBus)
endif()
# Qt SVG renders the macOS .icns at build time (src/RenderSvg.cpp). Other builds use it only for its test.
if(APPLE)
    find_package(Qt6 6.10 REQUIRED COMPONENTS Svg)
else()
    find_package(Qt6 6.10 QUIET OPTIONAL_COMPONENTS Svg)
endif()
# Links Qt6::DBus into a target and defines FARISTOL_DBUS for its D-Bus code, when D-Bus was found.
function(faristol_link_dbus target)
    if(TARGET Qt6::DBus)
        target_link_libraries(${target} PRIVATE Qt6::DBus)
        target_compile_definitions(${target} PRIVATE FARISTOL_DBUS)
    endif()
endfunction()
find_package(KF6Kirigami 6.0 REQUIRED)
# KDBusService keeps one Faristol per session on Linux: a relaunch raises the running app (issue #40).
# macOS gets single instance from Launch Services.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(KF6DBusAddons 6.0 REQUIRED)
endif()
find_package(KF6SyntaxHighlighting 6.0 REQUIRED)
find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)
# The Joplin Server sign-in goes to the OS keyring: Secret Service or KWallet on Linux, Keychain on
# macOS (src/JoplinServerCredentials.cpp).
find_package(Qt6Keychain REQUIRED)
# The settings and form dialogs use the kirigami-addons FormCard QML module. Only its run-time
# QML module is needed, not the KF6KirigamiAddons development package.
ecm_find_qmlmodule(org.kde.kirigamiaddons.formcard 1.11 REQUIRED)
# The reader plays video attachments with the QtMultimedia QML module (JOPL-0129). Only the
# run-time QML module and a media backend are needed, not the Qt6Multimedia development package.
ecm_find_qmlmodule(QtMultimedia 6.0 REQUIRED)
qt_standard_project_setup(REQUIRES 6.10)

add_subdirectory(src)
# QCoreApplication::applicationVersion.
target_compile_definitions(faristol PRIVATE FARISTOL_VERSION_STRING="${FARISTOL_RESOLVED_VERSION}")

set(faristol_id "com.canpicasoft.faristol")
# The installed AppStream file lists the release this build is for.
set(faristol_metainfo "${PROJECT_BINARY_DIR}/data/${faristol_id}.metainfo.xml")
faristol_write_metainfo(INPUT "${PROJECT_SOURCE_DIR}/data/${faristol_id}.metainfo.xml" OUTPUT "${faristol_metainfo}"
    VERSION "${FARISTOL_RESOLVED_VERSION}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/data/${faristol_id}.metainfo.xml")

if(APPLE)
    # macOS apps are bundles. The bundle is named Faristol.app, so OUTPUT_NAME is Faristol and the
    # executable is Faristol.app/Contents/MacOS/Faristol. Linux keeps the faristol executable.
    # The bundle goes to bin/ of the build tree, after RUNTIME_OUTPUT_DIRECTORY in src/CMakeLists.txt.
    set(faristol_icns "${PROJECT_BINARY_DIR}/data/macos/faristol.icns")
    set_target_properties(faristol PROPERTIES
        MACOSX_BUNDLE TRUE
        OUTPUT_NAME Faristol
        MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/data/macos/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "${faristol_id}"
        MACOSX_BUNDLE_BUNDLE_NAME Faristol
        # CFBundleShortVersionString and CFBundleVersion take MAJOR.MINOR.PATCH only.
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_LONG_VERSION_STRING "${FARISTOL_RESOLVED_VERSION}"
        MACOSX_BUNDLE_ICON_FILE faristol.icns
    )
    # Qt finalizes the target at the end of src/, before MACOSX_BUNDLE is set here, so it skips
    # its bundle setup. This is the run path from that setup, for the frameworks macdeployqt adds.
    set_property(TARGET faristol APPEND PROPERTY INSTALL_RPATH "@executable_path/../Frameworks")

    # The .icns is made at build time from the app SVG, so no binary icon is committed.
    find_program(FARISTOL_SIPS sips REQUIRED)
    find_program(FARISTOL_ICONUTIL iconutil REQUIRED)
    add_custom_command(OUTPUT "${faristol_icns}"
        COMMAND "${CMAKE_COMMAND}"
            "-DSVG=${PROJECT_SOURCE_DIR}/data/${faristol_id}.svg"
            "-DOUTPUT=${faristol_icns}"
            "-DWORK_DIR=${PROJECT_BINARY_DIR}/data/macos/icon"
            "-DSIPS=${FARISTOL_SIPS}"
            "-DICONUTIL=${FARISTOL_ICONUTIL}"
            "-DRENDER_SVG=$<TARGET_FILE:faristol-render-svg>"
            -P "${PROJECT_SOURCE_DIR}/cmake/FaristolMacIcon.cmake"
        DEPENDS "${PROJECT_SOURCE_DIR}/data/${faristol_id}.svg" "${PROJECT_SOURCE_DIR}/cmake/FaristolMacIcon.cmake"
            faristol-render-svg
        COMMENT "Making faristol.icns from ${faristol_id}.svg"
        VERBATIM)
    # The rule lives in this directory and faristol in src/, so a target here runs it.
    add_custom_target(faristol-macos-icon DEPENDS "${faristol_icns}")
    add_dependencies(faristol faristol-macos-icon)
    set_source_files_properties("${faristol_icns}" TARGET_DIRECTORY faristol PROPERTIES
        GENERATED TRUE
        MACOSX_PACKAGE_LOCATION Resources)
    target_sources(faristol PRIVATE "${faristol_icns}")
endif()

# On macOS, the bundle goes to the top of the install prefix; the other kinds keep the KDE defaults.
install(TARGETS faristol ${KDE_INSTALL_TARGETS_DEFAULT_ARGS} BUNDLE DESTINATION .)
# The desktop entry, the hicolor icon and the AppStream file are for Linux desktops only.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES data/${faristol_id}.desktop DESTINATION ${KDE_INSTALL_APPDIR})
    install(FILES data/${faristol_id}.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
    install(FILES "${faristol_metainfo}" DESTINATION ${KDE_INSTALL_METAINFODIR})
endif()
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
