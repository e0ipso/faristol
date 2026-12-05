find_package(Qt6 REQUIRED COMPONENTS QuickTest Test)
qt_add_executable(folio-library-tests librarytest.cpp)
target_link_libraries(folio-library-tests PRIVATE Qt6::Test folio-library)
add_test(NAME folio.headless-library COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:folio-library-tests>")

qt_add_executable(folio-api-server-tests folioapiservertest.cpp)
target_link_libraries(folio-api-server-tests PRIVATE Qt6::Test Qt6::HttpServer folio-desktop-library)
add_test(NAME folio.headless-api-server COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:folio-api-server-tests>")

qt_add_executable(folio-api-create-tests apicreatetest.cpp)
target_link_libraries(folio-api-create-tests PRIVATE Qt6::Test Qt6::HttpServer Qt6::Sql folio-library)
add_test(NAME folio.headless-api-create COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:folio-api-create-tests>")

qt_add_executable(folio-qml-tests quicktest.cpp)
target_link_libraries(folio-qml-tests PRIVATE Qt6::QuickTest folio-markdownplugin)
add_test(NAME folio.fixture COMMAND folio-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_fixture.qml")
add_test(NAME folio.markdown-sections COMMAND folio-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_markdown_sections.qml")
add_test(NAME folio.artwork-catalog COMMAND folio-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_artwork_catalog.qml")
add_test(NAME folio.cover-contrast COMMAND folio-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_cover_contrast.qml")
add_test(NAME folio.markdown-editor COMMAND folio-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_markdown_editor.qml")
set_tests_properties(folio.fixture folio.markdown-sections folio.artwork-catalog folio.cover-contrast folio.markdown-editor PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
# The editor test loads NoteStyle when its file loads, where a binding loop shows (JOPL-0182).
# QtTest cannot catch a warning logged before the first test function, so ctest does.
set_tests_properties(folio.markdown-editor PROPERTIES FAIL_REGULAR_EXPRESSION "Binding loop detected")

qt_add_executable(folio-connected-tests connectedtest.cpp)
folio_add_sample_attachments(folio-connected-tests)
target_compile_definitions(folio-connected-tests PRIVATE FOLIO_ATTACHMENTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/attachments"
    FOLIO_WORD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/word")
target_link_libraries(folio-connected-tests PRIVATE Qt6::QuickTest Qt6::Qml Qt6::Quick Qt6::Widgets Qt6::DBus Qt6::Sql folio-desktop-library folio-markdownplugin)
# The runners link the Markdown editor's static QML module. Distribution Qt builds find their
# shared QML plugins at run time, as the app does.
get_target_property(qt_library_type Qt6::Core TYPE)
if(qt_library_type STREQUAL "SHARED_LIBRARY")
    set_target_properties(folio-qml-tests folio-connected-tests PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
endif()
add_test(NAME folio.connected-reader COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_connected.qml")
add_test(NAME folio.loopback-api COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_loopback_api.qml")
add_test(NAME folio.notebook-navigation COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_notebook_navigation.qml")
add_test(NAME folio.search COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_search.qml")
add_test(NAME folio.connection-actions COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_connection_actions.qml")
add_test(NAME folio.connection-preferences COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_connection_preferences.qml")
add_test(NAME folio.window-state COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_window_state.qml")
add_test(NAME folio.sync-target COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_sync_target.qml")
add_test(NAME folio.fixture-attachments COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_fixture_attachments.qml")
add_test(NAME folio.sync-folder COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_sync_folder.qml")
add_test(NAME folio.announcements COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_announcements.qml")
add_test(NAME folio.read-only COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_read_only.qml")
add_test(NAME folio.configure COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_configure.qml")
add_test(NAME folio.cover-override COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_cover_override.qml")
add_test(NAME folio.first-run COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_first_run.qml")
add_test(NAME folio.scratchpad COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_scratchpad.qml")
add_test(NAME folio.import COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_import.qml")
add_test(NAME folio.formcard COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_formcard.qml")
add_test(NAME folio.startup COMMAND folio-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_startup.qml")
set_tests_properties(folio.connected-reader folio.loopback-api folio.notebook-navigation folio.search folio.connection-actions folio.connection-preferences folio.window-state folio.sync-target folio.fixture-attachments folio.sync-folder folio.announcements folio.read-only folio.configure folio.cover-override folio.first-run folio.scratchpad folio.import folio.formcard folio.startup PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=org.kde.desktop")
# These suites open Main.qml. A binding loop there may show while a test file loads, before
# QtTest can catch it, so ctest fails them on the warning (JOPL-0182, JOPL-0186).
set_tests_properties(folio.connected-reader folio.notebook-navigation folio.search folio.connection-actions
    folio.connection-preferences folio.window-state folio.sync-folder folio.announcements folio.read-only
    folio.configure folio.cover-override folio.first-run folio.scratchpad folio.import folio.startup PROPERTIES
    FAIL_REGULAR_EXPRESSION "Binding loop detected")

qt_add_executable(folio-scratchpad-storage-tests scratchpadstoragetest.cpp)
target_link_libraries(folio-scratchpad-storage-tests PRIVATE Qt6::Test folio-desktop-library)
set_target_properties(folio-scratchpad-storage-tests PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
add_test(NAME folio.scratchpad-storage COMMAND folio-scratchpad-storage-tests)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    qt_add_executable(folio-attachment-cache-tests attachmentcachetest.cpp)
    folio_add_sample_attachments(folio-attachment-cache-tests)
    target_link_libraries(folio-attachment-cache-tests PRIVATE Qt6::Test folio-desktop-library)
    set_target_properties(folio-attachment-cache-tests PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
    add_test(NAME folio.attachment-cache COMMAND folio-attachment-cache-tests)
endif()

# Live colour scheme switching needs the KDE platform theme, a private session bus and a
# disposable kdeglobals, which color-scheme-session.sh provides.
add_test(NAME folio.color-scheme COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/color-scheme-session.sh"
    "$<TARGET_FILE:folio-connected-tests>" -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_color_scheme.qml")
set_tests_properties(folio.color-scheme PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=org.kde.desktop"
    FAIL_REGULAR_EXPRESSION "Binding loop detected")

# The installed AppStream file, with the release entry the configure step adds (JOPL-0222).
find_program(APPSTREAMCLI appstreamcli)
if(APPSTREAMCLI)
    add_test(NAME folio.metainfo COMMAND "${APPSTREAMCLI}" validate --no-net "${folio_metainfo}")
endif()
# The package.json version reaches the project, the app and the AppStream file (JOPL-0222).
add_test(NAME folio.version COMMAND "${CMAKE_COMMAND}" -DFOLIO_SOURCE_DIR=${PROJECT_SOURCE_DIR}
    -DFOLIO_BINARY_DIR=${PROJECT_BINARY_DIR} -DFOLIO_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/folio-version
    -DFOLIO_BUILT_VERSION=${FOLIO_RESOLVED_VERSION} -DFOLIO_OVERRIDE=${FOLIO_VERSION} -DFOLIO_METAINFO=${folio_metainfo}
    -P "${PROJECT_SOURCE_DIR}/cmake/FolioVersionTest.cmake")
find_program(DESKTOP_FILE_VALIDATE desktop-file-validate)
if(DESKTOP_FILE_VALIDATE)
    add_test(NAME folio.desktop-entry COMMAND "${DESKTOP_FILE_VALIDATE}"
        "${PROJECT_SOURCE_DIR}/data/${folio_id}.desktop")
endif()

# The large library benchmark (JOPL-0207) generates a 2 GB sync folder and takes many minutes, so
# the dev test preset leaves out the "benchmark" label. Run it with
# `ctest --test-dir build/dev -L benchmark`, or a smaller library with
# `FOLIO_BENCH_SCALE=0.2 ctest --test-dir build/dev -L benchmark`.
qt_add_executable(folio-large-library-bench bench/largelibrarybench.cpp)
target_link_libraries(folio-large-library-bench PRIVATE Qt6::QuickTest Qt6::Qml Qt6::Quick Qt6::Widgets
    Qt6::DBus Qt6::Sql folio-desktop-library folio-markdownplugin)
if(qt_library_type STREQUAL "SHARED_LIBRARY")
    set_target_properties(folio-large-library-bench PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
endif()
find_program(PYTHON3 python3)
if(PYTHON3)
    add_test(NAME folio.bench.large-library COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/bench/run-large-library.sh"
        "$<TARGET_FILE:folio-large-library-bench>")
    set_tests_properties(folio.bench.large-library PROPERTIES LABELS benchmark TIMEOUT 7200)
endif()
