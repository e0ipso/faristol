qt_add_executable(joplin-folio main.cpp Api.cpp Api.h FixtureSource.cpp FixtureSource.h Library.cpp Library.h LibraryModel.cpp LibraryModel.h LibraryRows.cpp LibraryRows.h LibrarySource.cpp LibrarySource.h NoteCache.cpp NoteCache.h RemoteSearch.h ScratchpadSource.cpp ScratchpadSource.h SearchIndex.cpp SearchIndex.h ShelfRows.cpp ShelfRows.h SidebarRows.cpp SidebarRows.h SyncFolderCache.cpp SyncFolderCache.h SyncFolderSource.cpp SyncFolderSource.h SyncTarget.cpp SyncTarget.h WindowStartup.cpp WindowStartup.h)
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

# The scripts that SearchIndex runs on its worker threads (JOPL-0209), at :/folio/search.
function(folio_add_search_scripts target)
    qt_add_resources(${target} "folio_search_scripts"
        PREFIX "/folio/search"
        BASE "${PROJECT_SOURCE_DIR}/src"
        FILES
            "${PROJECT_SOURCE_DIR}/src/MarkdownSections.js"
            "${PROJECT_SOURCE_DIR}/src/SearchText.js"
    )
endfunction()
folio_add_search_scripts(joplin-folio)

target_link_libraries(joplin-folio PRIVATE
    Qt6::Widgets Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::DBus Qt6::Sql KF6::Kirigami folio-markdownplugin
)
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
