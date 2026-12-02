qt_add_executable(joplin-folio main.cpp Api.cpp Api.h FixtureSource.cpp FixtureSource.h Library.cpp Library.h LibrarySource.cpp LibrarySource.h SyncFolderSource.cpp SyncFolderSource.h SyncTarget.cpp SyncTarget.h)
target_link_libraries(joplin-folio PRIVATE
    Qt6::Widgets Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::DBus KF6::Kirigami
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
    QML_FILES
        Main.qml
        Announcer.qml
        Breadcrumbs.qml
        ConfigurePage.qml
        FirstRunPage.qml
        Jacket.qml
        MarkdownSections.js
        NotebookArtwork.js
        Sample.js
)
