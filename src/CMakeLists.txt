qt_add_library(faristol-library STATIC
    AboutInfo.cpp AboutInfo.h
    Api.cpp Api.h
    ApiCreateJournal.cpp ApiCreateJournal.h
    FaristolApiAccess.cpp FaristolApiAccess.h
    FaristolAttachmentIngress.cpp FaristolAttachmentIngress.h
    FaristolClientCredentials.cpp FaristolClientCredentials.h
    FaristolMcpOAuth.cpp FaristolMcpOAuth.h
    FaristolOAuth.h
    FaristolMcpTransport.cpp FaristolMcpTransport.h
    FaristolMcpTools.cpp FaristolMcpTools.h
    FaristolResourceLinks.cpp FaristolResourceLinks.h
    FaristolServer.cpp FaristolServer.h
    FaristolTlsIdentity.cpp FaristolTlsIdentity.h
    FaristolTransferTickets.cpp FaristolTransferTickets.h
    FaristolTrashTree.cpp FaristolTrashTree.h
    JoplinItemCodec.cpp JoplinItemCodec.h
    JoplinServerCache.cpp JoplinServerCache.h
    JoplinServerCredentials.cpp JoplinServerCredentials.h
    JoplinServerRequests.h
    JoplinServerSource.cpp JoplinServerSource.h
    JoplinServerWrites.cpp
    LibraryModel.cpp LibraryModel.h
    LibraryOperations.cpp LibraryOperations.h
    LibraryCreates.cpp
    LibraryTrash.cpp
    LibrarySource.cpp LibrarySource.h
    NoteCache.cpp NoteCache.h
    NotebookMove.cpp NotebookMove.h
    OwnerOnlyFile.cpp OwnerOnlyFile.h
    RemoteSearch.h
    RequestQueue.cpp RequestQueue.h
    SearchIndex.cpp SearchIndex.h
    SyncFolderCache.cpp SyncFolderCache.h
    SyncFolderSource.cpp SyncFolderSource.h
    SyncTarget.cpp SyncTarget.h
)
target_include_directories(faristol-library PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(faristol-library PRIVATE FARISTOL_VERSION_STRING="${FARISTOL_RESOLVED_VERSION}")
target_link_libraries(faristol-library PUBLIC Qt6::Core Qt6::Network PRIVATE Qt6::Gui Qt6::HttpServer Qt6::Qml Qt6::Sql OpenSSL::Crypto
    Qt6Keychain::Qt6Keychain)
# The scripts run in the search workers' JS engines.
qt_add_resources(faristol-library "faristol_search_scripts"
    PREFIX "/faristol/search"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES MarkdownSections.js SearchText.js
)
# The full GPL-3.0 text for the About Faristol page, at :/faristol/LICENSE.
qt_add_resources(faristol-library "faristol_license"
    PREFIX "/faristol"
    BASE "${PROJECT_SOURCE_DIR}"
    FILES "${PROJECT_SOURCE_DIR}/LICENSE"
)
# The REST API contract that GET /v1/openapi.yaml serves, at :/faristol/api/openapi.yaml.
qt_add_resources(faristol-library "faristol_openapi"
    PREFIX "/faristol/api"
    BASE "${PROJECT_SOURCE_DIR}/docs/api"
    FILES "${PROJECT_SOURCE_DIR}/docs/api/openapi.yaml"
)
# The app icon at :/faristol/icons. The About Faristol page shows it on every platform, and macOS,
# which has no freedesktop icon theme, also uses it as the window icon (main.cpp).
qt_add_resources(faristol-library "faristol_app_icon"
    PREFIX "/faristol/icons"
    BASE "${PROJECT_SOURCE_DIR}/data"
    FILES "${PROJECT_SOURCE_DIR}/data/com.canpicasoft.faristol.svg"
)
# Library versions for the About Faristol page. ecm_find_qmlmodule reads the kirigami-addons
# version from the module's kde-qmlmodule.version file; an unknown version stays empty.
set(faristol_kirigami_addons_version "${org.kde.kirigamiaddons.formcard-QMLModule_VERSION}")
target_compile_definitions(faristol-library PRIVATE
    FARISTOL_KIRIGAMI_VERSION="${KF6Kirigami_VERSION}"
    FARISTOL_SYNTAXHIGHLIGHTING_VERSION="${KF6SyntaxHighlighting_VERSION}"
    FARISTOL_KIRIGAMI_ADDONS_VERSION="${faristol_kirigami_addons_version}"
)

qt_add_library(faristol-desktop-library STATIC
    DesktopShell.cpp DesktopShell.h
    FixtureSource.cpp FixtureSource.h
    FaristolApiHost.cpp FaristolApiHost.h
    FaristolApiMutation.h
    Library.cpp Library.h
    LibraryDesktopMove.cpp
    LibraryDesktopNotebookMove.cpp
    LibraryDesktopRename.cpp
    LibraryDesktopRequests.h
    LibraryDesktopTrash.cpp
    LibraryRows.cpp LibraryRows.h
    ScratchpadSource.cpp ScratchpadSource.h
    ShelfRows.cpp ShelfRows.h
    SidebarRows.cpp SidebarRows.h
    WindowStartup.cpp WindowStartup.h
)
# DesktopShell's status icon is a QSystemTrayIcon with a QMenu, and on Linux it watches the status
# notifier host on the session bus (issue #40).
# The macOS menu bar icon (DesktopShell.cpp), a template image drawn from the app icon.
qt_add_resources(faristol-desktop-library "faristol_menubar_icon"
    PREFIX "/faristol/icons"
    BASE "${PROJECT_SOURCE_DIR}/data/macos"
    FILES "${PROJECT_SOURCE_DIR}/data/macos/faristol-menubar.svg"
)
target_link_libraries(faristol-desktop-library PUBLIC faristol-library PRIVATE Qt6::Quick Qt6::Widgets)
faristol_link_dbus(faristol-desktop-library)
if(APPLE)
    # DesktopShell holds off App Nap while the API server runs with the window hidden (issue #40).
    # The root CMakeLists.txt enables OBJCXX. ARC keeps the activity token retained.
    target_sources(faristol-desktop-library PRIVATE AppNap.h AppNap.mm)
    set_source_files_properties(AppNap.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    target_link_libraries(faristol-desktop-library PRIVATE "-framework Foundation")
endif()

qt_add_executable(faristol main.cpp)
# Markdown for the editor, the reader and the import wizard, shared with the QML tests. WordFile
# runs pandoc as a separate program, so no conversion library is linked (JOPL-0139).
qt_add_library(faristol-markdown STATIC)
qt_add_qml_module(faristol-markdown
    URI com.canpicasoft.faristol.markdown
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/com/canpicasoft/faristol/markdown"
    SOURCES
        Clipboard.cpp Clipboard.h
        CodeBlockHighlighter.cpp CodeBlockHighlighter.h
        CodeHighlighting.cpp CodeHighlighting.h
        MarkdownCodeHighlighter.cpp MarkdownCodeHighlighter.h
        MarkdownDocument.cpp MarkdownDocument.h
        MarkdownFile.cpp MarkdownFile.h
        MarkdownImport.h
        MarkdownText.cpp MarkdownText.h
        MarkdownSource.cpp MarkdownSource.h
        MarkdownSourceText.cpp MarkdownSourceText.h
        MarkdownStyle.cpp MarkdownStyle.h
        MarkdownWindow.cpp MarkdownWindow.h
        MarkdownWriter.cpp MarkdownWriter.h
        NoteChunks.cpp NoteChunks.h
        PastedFiles.cpp PastedFiles.h
        TextScale.cpp TextScale.h
        WordFile.cpp WordFile.h
)
target_include_directories(faristol-markdown PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(faristol-markdown PRIVATE Qt6::Gui Qt6::Quick Qt6::Widgets KF6::SyntaxHighlighting)

# The fixture library's attachments (JOPL-0126), which FixtureSource reads from :/faristol/attachments.
# Only the connected tests compile them in; the app never opens the fixture library (JOPL-0105).
function(faristol_add_sample_attachments target)
    qt_add_resources(${target} "faristol_sample_attachments"
        PREFIX "/faristol/attachments"
        BASE "${PROJECT_SOURCE_DIR}/tests/data/attachments"
        FILES
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/attachments.json"
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/whiteboard.png"
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/desktop-tour.webm"
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/warranty.pdf"
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/inventory.odt"
    )
endfunction()

# Renders an SVG to a PNG with Qt SVG: the macOS build makes the .icns with it, and a test checks it.
if(TARGET Qt6::Svg)
    qt_add_executable(faristol-render-svg RenderSvg.cpp)
    target_link_libraries(faristol-render-svg PRIVATE Qt6::Gui Qt6::Svg)
endif()

target_link_libraries(faristol PRIVATE
    Qt6::Widgets Qt6::Quick Qt6::QuickControls2 KF6::Kirigami faristol-desktop-library faristol-markdownplugin
)
faristol_link_dbus(faristol)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # A relaunch raises the running app instead of starting another one (issue #40).
    target_link_libraries(faristol PRIVATE KF6::DBusAddons)
    target_compile_definitions(faristol PRIVATE FARISTOL_SINGLE_INSTANCE)
endif()
option(FARISTOL_FLATPAK_THEME "Use the KDE Settings portal for live theme updates in Flatpak" OFF)
if(FARISTOL_FLATPAK_THEME)
    find_package(KF6ColorScheme REQUIRED)
    find_package(KF6Config REQUIRED)
    find_package(KF6IconThemes REQUIRED)
    target_sources(faristol PRIVATE FlatpakTheme.cpp FlatpakTheme.h)
    target_compile_definitions(faristol PRIVATE FARISTOL_FLATPAK_THEME)
    target_link_libraries(faristol PRIVATE KF6::ColorScheme KF6::ConfigCore KF6::IconThemes)
endif()
set_target_properties(faristol PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Distribution Qt builds discover their shared QML plugins at runtime.
get_target_property(qt_library_type Qt6::Core TYPE)
if(qt_library_type STREQUAL "SHARED_LIBRARY")
    set(faristol_qml_scan NO_IMPORT_SCAN)
endif()
qt_add_qml_module(faristol
    ${faristol_qml_scan}
    URI com.canpicasoft.faristol
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/com/canpicasoft/faristol"
    # qmllint finds the editor's document module in the build tree.
    IMPORT_PATH "${CMAKE_BINARY_DIR}/qml"
    DEPENDENCIES com.canpicasoft.faristol.markdown
    QML_FILES
        Main.qml
        Announcer.qml
        Breadcrumbs.qml
        ConfigurePage.qml
        ApiServerPage.qml
        AboutPage.qml
        FirstRunPage.qml
        ImportWizard.qml
        Jacket.qml
        MarkdownEditor.qml
        MarkdownFindBar.qml
        MarkdownFormatBar.qml
        NoteAttachment.qml
        NoteCodeFrame.qml
        NoteTableFrames.qml
        NoteDragSource.qml
        NoteStyle.qml
        ScaledHeading.qml
        NoteVideo.qml
        ReuseListView.qml
        AnnouncementQueue.js
        MarkdownSections.js
        NoteLink.js
        SearchText.js
        NotebookArtwork.js
        NotebookTree.qml
        NotebookScopePicker.qml
        NotebookTreeRows.js
        ReadableColor.js
        StartupProgress.qml
    # tools/paper-grain.py writes the tile.
    RESOURCES
        textures/paper-grain.png
)

# Without a freedesktop icon theme (macOS), the app carries the Breeze icons that it shows, as the
# "breeze" theme under :/icons. main.cpp selects them. Linux uses the system theme.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include("${PROJECT_SOURCE_DIR}/cmake/FaristolBreezeIcons.cmake")
    faristol_find_breeze_icons()
    set(faristol_breeze_list "${PROJECT_SOURCE_DIR}/data/macos/breeze-icons.txt")
    set(faristol_breeze_dir "${CMAKE_CURRENT_BINARY_DIR}/breeze-icons")
    faristol_stage_breeze_icons(faristol_breeze_files
        LIST "${faristol_breeze_list}"
        ICONS_DIR "${FARISTOL_BREEZE_ICONS_DIR}"
        OUTPUT_DIR "${faristol_breeze_dir}"
    )
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${faristol_breeze_list}")
    qt_add_resources(faristol "faristol_breeze_icons"
        PREFIX "/icons/breeze"
        BASE "${faristol_breeze_dir}"
        FILES ${faristol_breeze_files}
    )
endif()
