cmake_minimum_required(VERSION 3.25)
project(JoplinFolio VERSION 0.1.0 LANGUAGES CXX)

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs6)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(CTest)
include(KDEClangFormat)
include(ECMFindQmlModule)
include(FeatureSummary)
kde_clang_format(src/Api.h src/Api.cpp src/FixtureSource.h src/FixtureSource.cpp src/Library.h src/Library.cpp src/LibraryModel.h src/LibraryModel.cpp src/LibraryRows.h src/LibraryRows.cpp src/LibrarySource.h src/LibrarySource.cpp src/NoteCache.h src/NoteCache.cpp src/SearchIndex.h src/SearchIndex.cpp src/ShelfRows.h src/ShelfRows.cpp src/SidebarRows.h src/SidebarRows.cpp src/MarkdownDocument.h src/MarkdownDocument.cpp src/MarkdownSource.h src/MarkdownSource.cpp src/MarkdownWindow.h src/MarkdownWindow.cpp src/MarkdownWriter.h src/MarkdownWriter.cpp src/SyncFolderSource.h src/SyncFolderSource.cpp src/SyncTarget.h src/SyncTarget.cpp src/main.cpp tests/quicktest.cpp tests/bench/largelibrarybench.cpp)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.6 REQUIRED COMPONENTS Widgets Quick QuickControls2 Network DBus Sql)
find_package(KF6Kirigami 6.0 REQUIRED)
# The settings and form dialogs use the kirigami-addons FormCard QML module. Only its run-time
# QML module is needed, not the KF6KirigamiAddons development package.
ecm_find_qmlmodule(org.kde.kirigamiaddons.formcard 1.11 REQUIRED)
# The reader plays video attachments with the QtMultimedia QML module (JOPL-0129). Only the
# run-time QML module and a media backend are needed, not the Qt6Multimedia development package.
ecm_find_qmlmodule(QtMultimedia 6.0 REQUIRED)
qt_standard_project_setup(REQUIRES 6.6)

add_subdirectory(src)

set(folio_id "com.canpicasoft.joplin-folio")
install(TARGETS joplin-folio ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES data/${folio_id}.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES data/${folio_id}.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)
install(FILES data/${folio_id}.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
