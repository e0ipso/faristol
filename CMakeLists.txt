cmake_minimum_required(VERSION 3.25)

# The version comes from the root package.json, which semantic-release updates. Builds outside
# the checkout, or for a release that is not committed yet, pass -DFOLIO_VERSION=<version>.
include("${CMAKE_CURRENT_LIST_DIR}/cmake/FolioVersion.cmake")
set(FOLIO_VERSION "" CACHE STRING "Folio release version; empty reads the root package.json")
set(FOLIO_PACKAGE_JSON "${CMAKE_CURRENT_LIST_DIR}/package.json" CACHE FILEPATH "package.json that gives the default version")
folio_resolve_version(FOLIO_RESOLVED_VERSION PACKAGE_JSON "${FOLIO_PACKAGE_JSON}" OVERRIDE "${FOLIO_VERSION}")
folio_version_core(folio_version_core "${FOLIO_RESOLVED_VERSION}")
if(FOLIO_VERSION STREQUAL "")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FOLIO_PACKAGE_JSON}")
endif()

project(JoplinFolio VERSION ${folio_version_core} LANGUAGES CXX)

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs6)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(CTest)
include(KDEClangFormat)
include(ECMFindQmlModule)
include(FeatureSummary)
# Every C++ source, as the declared clang-format check reads them.
file(GLOB folio_format_files CONFIGURE_DEPENDS src/*.h src/*.cpp tests/*.cpp tests/bench/*.cpp)
kde_clang_format(${folio_format_files})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.10 REQUIRED COMPONENTS Widgets Quick QuickControls2 Network HttpServer DBus Sql)
find_package(KF6Kirigami 6.0 REQUIRED)
find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)
# The settings and form dialogs use the kirigami-addons FormCard QML module. Only its run-time
# QML module is needed, not the KF6KirigamiAddons development package.
ecm_find_qmlmodule(org.kde.kirigamiaddons.formcard 1.11 REQUIRED)
# The reader plays video attachments with the QtMultimedia QML module (JOPL-0129). Only the
# run-time QML module and a media backend are needed, not the Qt6Multimedia development package.
ecm_find_qmlmodule(QtMultimedia 6.0 REQUIRED)
qt_standard_project_setup(REQUIRES 6.10)

add_subdirectory(src)
# QCoreApplication::applicationVersion.
target_compile_definitions(joplin-folio PRIVATE FOLIO_VERSION_STRING="${FOLIO_RESOLVED_VERSION}")

set(folio_id "com.canpicasoft.joplin-folio")
# The installed AppStream file lists the release this build is for.
set(folio_metainfo "${PROJECT_BINARY_DIR}/data/${folio_id}.metainfo.xml")
folio_write_metainfo(INPUT "${PROJECT_SOURCE_DIR}/data/${folio_id}.metainfo.xml" OUTPUT "${folio_metainfo}"
    VERSION "${FOLIO_RESOLVED_VERSION}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/data/${folio_id}.metainfo.xml")
install(TARGETS joplin-folio ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES data/${folio_id}.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES data/${folio_id}.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
install(FILES "${folio_metainfo}" DESTINATION ${KDE_INSTALL_METAINFODIR})
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
