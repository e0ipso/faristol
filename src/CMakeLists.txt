qt_add_library(folio-library STATIC
    Api.cpp Api.h
    ApiCreateJournal.cpp ApiCreateJournal.h
    FolioApiAccess.cpp FolioApiAccess.h
    FolioAttachmentIngress.cpp FolioAttachmentIngress.h
    FolioClientCredentials.cpp FolioClientCredentials.h
    FolioMcpOAuth.cpp FolioMcpOAuth.h
    FolioOAuth.h
    FolioMcpTransport.cpp FolioMcpTransport.h
    FolioMcpTools.cpp FolioMcpTools.h
    FolioResourceLinks.cpp FolioResourceLinks.h
    FolioServer.cpp FolioServer.h
    FolioTlsIdentity.cpp FolioTlsIdentity.h
    FolioTrashTree.cpp FolioTrashTree.h
    LibraryModel.cpp LibraryModel.h
    LibraryOperations.cpp LibraryOperations.h
    LibraryCreates.cpp
    LibraryTrash.cpp
    LibrarySource.cpp LibrarySource.h
    NoteCache.cpp NoteCache.h
    RemoteSearch.h
    SearchIndex.cpp SearchIndex.h
    SyncFolderCache.cpp SyncFolderCache.h
    SyncFolderSource.cpp SyncFolderSource.h
    SyncTarget.cpp SyncTarget.h
)
target_include_directories(folio-library PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(folio-library PRIVATE FOLIO_VERSION_STRING="${FOLIO_RESOLVED_VERSION}")
target_link_libraries(folio-library PUBLIC Qt6::Core Qt6::Network PRIVATE Qt6::Gui Qt6::HttpServer Qt6::Qml Qt6::Sql OpenSSL::Crypto)
# The scripts run in the search workers' JS engines.
qt_add_resources(folio-library "folio_search_scripts"
    PREFIX "/folio/search"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES MarkdownSections.js SearchText.js
)

qt_add_library(folio-desktop-library STATIC
    FixtureSource.cpp FixtureSource.h
    FolioApiHost.cpp FolioApiHost.h
    FolioApiMutation.h
    Library.cpp Library.h
    LibraryRows.cpp LibraryRows.h
    ScratchpadSource.cpp ScratchpadSource.h
    ShelfRows.cpp ShelfRows.h
    SidebarRows.cpp SidebarRows.h
    WindowStartup.cpp WindowStartup.h
)
target_link_libraries(folio-desktop-library PUBLIC folio-library PRIVATE Qt6::Quick)

qt_add_executable(joplin-folio main.cpp)
# Markdown for the editor, the reader and the import wizard, shared with the QML tests. WordFile
# runs pandoc as a separate program, so no conversion library is linked (JOPL-0139).
qt_add_library(folio-markdown STATIC)
qt_add_qml_module(folio-markdown
    URI com.canpicasoft.folio.markdown
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/com/canpicasoft/folio/markdown"
    SOURCES
        MarkdownDocument.cpp MarkdownDocument.h
        MarkdownFile.cpp MarkdownFile.h
        MarkdownImport.h
        MarkdownText.cpp MarkdownText.h
        MarkdownSource.cpp MarkdownSource.h
        MarkdownStyle.cpp MarkdownStyle.h
        MarkdownWindow.cpp MarkdownWindow.h
        MarkdownWriter.cpp MarkdownWriter.h
        NoteChunks.cpp NoteChunks.h
        WordFile.cpp WordFile.h
)
target_link_libraries(folio-markdown PRIVATE Qt6::Gui Qt6::Quick)

# The fixture library's attachments (JOPL-0126), which FixtureSource reads from :/folio/attachments.
# Only the connected tests compile them in; the app never opens the fixture library (JOPL-0105).
function(folio_add_sample_attachments target)
    qt_add_resources(${target} "folio_sample_attachments"
        PREFIX "/folio/attachments"
        BASE "${PROJECT_SOURCE_DIR}/tests/data/attachments"
        FILES
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/attachments.json"
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/whiteboard.png"
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/desktop-tour.webm"
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/warranty.pdf"
            "${PROJECT_SOURCE_DIR}/tests/data/attachments/inventory.odt"
    )
endfunction()

target_link_libraries(joplin-folio PRIVATE
    Qt6::Widgets Qt6::Quick Qt6::QuickControls2 Qt6::DBus KF6::Kirigami folio-desktop-library folio-markdownplugin
)
option(FOLIO_FLATPAK_THEME "Use the KDE Settings portal for live theme updates in Flatpak" OFF)
if(FOLIO_FLATPAK_THEME)
    find_package(KF6ColorScheme REQUIRED)
    find_package(KF6Config REQUIRED)
    find_package(KF6IconThemes REQUIRED)
    target_sources(joplin-folio PRIVATE FlatpakTheme.cpp FlatpakTheme.h)
    target_compile_definitions(joplin-folio PRIVATE FOLIO_FLATPAK_THEME)
    target_link_libraries(joplin-folio PRIVATE KF6::ColorScheme KF6::ConfigCore KF6::IconThemes)
endif()
set_target_properties(joplin-folio PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Distribution Qt builds discover their shared QML plugins at runtime.
get_target_property(qt_library_type Qt6::Core TYPE)
if(qt_library_type STREQUAL "SHARED_LIBRARY")
    set(folio_qml_scan NO_IMPORT_SCAN)
endif()
qt_add_qml_module(joplin-folio
    ${folio_qml_scan}
    URI com.canpicasoft.folio
    VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/com/canpicasoft/folio"
    # qmllint finds the editor's document module in the build tree.
    IMPORT_PATH "${CMAKE_BINARY_DIR}/qml"
    DEPENDENCIES com.canpicasoft.folio.markdown
    QML_FILES
        Main.qml
        Announcer.qml
        Breadcrumbs.qml
        ConfigurePage.qml
        ApiServerPage.qml
        FirstRunPage.qml
        ImportWizard.qml
        Jacket.qml
        MarkdownEditor.qml
        MarkdownFindBar.qml
        MarkdownFormatBar.qml
        NoteAttachment.qml
        NoteCodeFrame.qml
        NoteDragSource.qml
        NoteStyle.qml
        NoteVideo.qml
        AnnouncementQueue.js
        MarkdownSections.js
        NoteLink.js
        SearchText.js
        NotebookArtwork.js
        NotebookTree.qml
        NotebookTreeRows.js
        StartupProgress.qml
)
