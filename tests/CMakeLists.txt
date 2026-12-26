find_package(Qt6 REQUIRED COMPONENTS QuickTest Test)
qt_add_executable(faristol-library-tests librarytest.cpp)
target_link_libraries(faristol-library-tests PRIVATE Qt6::Test faristol-library)
add_test(NAME faristol.headless-library COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-library-tests>")

qt_add_executable(faristol-cover-tests librarycovertest.cpp)
target_link_libraries(faristol-cover-tests PRIVATE Qt6::Gui Qt6::Test faristol-desktop-library)
add_test(NAME faristol.headless-covers COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-cover-tests>")

# The local file of a note and the Markdown export of a note body.
qt_add_executable(faristol-note-file-tests notefiletest.cpp)
target_link_libraries(faristol-note-file-tests PRIVATE Qt6::Test faristol-desktop-library)
add_test(NAME faristol.headless-note-files COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-note-file-tests>")

qt_add_executable(faristol-desktop-trash-tests librarytrashtest.cpp)
target_link_libraries(faristol-desktop-trash-tests PRIVATE Qt6::HttpServer Qt6::Test faristol-desktop-library)
add_test(NAME faristol.headless-desktop-trash COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-desktop-trash-tests>")

qt_add_executable(faristol-desktop-move-tests librarymovetest.cpp)
target_link_libraries(faristol-desktop-move-tests PRIVATE Qt6::HttpServer Qt6::Test faristol-desktop-library)
add_test(NAME faristol.headless-desktop-move COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-desktop-move-tests>")

qt_add_executable(faristol-api-server-tests faristolapiservertest.cpp)
target_link_libraries(faristol-api-server-tests PRIVATE Qt6::Test Qt6::HttpServer faristol-desktop-library)
# The source-tree contract that GET /v1/openapi.yaml must serve byte for byte.
target_compile_definitions(faristol-api-server-tests PRIVATE FARISTOL_OPENAPI_FILE="${PROJECT_SOURCE_DIR}/docs/api/openapi.yaml")
add_test(NAME faristol.headless-api-server COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-api-server-tests>")

# The background mode controller and its status icon (issue #40). Offscreen has no system tray, so
# the test gives the controller a tray probe.
qt_add_executable(faristol-desktop-shell-tests desktopshelltest.cpp)
target_link_libraries(faristol-desktop-shell-tests PRIVATE Qt6::Test Qt6::Widgets faristol-desktop-library)
faristol_link_dbus(faristol-desktop-shell-tests)
add_test(NAME faristol.headless-desktop-shell COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION QT_QPA_PLATFORM=offscreen "$<TARGET_FILE:faristol-desktop-shell-tests>")

qt_add_executable(faristol-api-create-tests apicreatetest.cpp)
target_link_libraries(faristol-api-create-tests PRIVATE Qt6::Test Qt6::HttpServer Qt6::Sql faristol-library)
add_test(NAME faristol.headless-api-create COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-api-create-tests>")

# The Joplin Server credential store and server URL check. The test points the session bus at an
# address with no bus, so the keyring is unavailable and no real keyring is touched.
qt_add_executable(faristol-credentials-tests credentialstoretest.cpp)
target_link_libraries(faristol-credentials-tests PRIVATE Qt6::Test faristol-library)
add_test(NAME faristol.headless-credentials COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-credentials-tests>")

# The loopback fake Joplin Server (docs/research/joplin-server-sync.md, "Fake server scope") and
# its smoke test.
qt_add_library(faristol-joplin-server-fixture STATIC joplinserverfixture.cpp joplinserverfixture.h)
target_include_directories(faristol-joplin-server-fixture PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(faristol-joplin-server-fixture PUBLIC Qt6::Core Qt6::Network Qt6::HttpServer faristol-library)
qt_add_executable(faristol-joplin-server-fixture-tests joplinserverfixturetest.cpp)
target_link_libraries(faristol-joplin-server-fixture-tests PRIVATE Qt6::Test faristol-joplin-server-fixture)
add_test(NAME faristol.headless-joplin-server-fixture COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-joplin-server-fixture-tests>")

# The Joplin Server library source against the fake server: sign-in, the delta walk, session
# renewal, unreachable servers and the refusal of plain http. Its credential stores keep their
# keyring in memory.
qt_add_executable(faristol-joplin-server-tests joplinserversourcetest.cpp)
target_link_libraries(faristol-joplin-server-tests PRIVATE Qt6::Test faristol-desktop-library faristol-joplin-server-fixture)
add_test(NAME faristol.headless-joplin-server COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION "$<TARGET_FILE:faristol-joplin-server-tests>")

# The text size factor on the application fonts (issue #71).
qt_add_executable(faristol-text-scale-tests textscaletest.cpp)
target_link_libraries(faristol-text-scale-tests PRIVATE Qt6::Test Qt6::Widgets faristol-markdown)
add_test(NAME faristol.text-scale COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
    --unset=DBUS_SESSION_BUS_ADDRESS --unset=KDE_FULL_SESSION QT_QPA_PLATFORM=offscreen "$<TARGET_FILE:faristol-text-scale-tests>")

qt_add_executable(faristol-qml-tests quicktest.cpp)
# The runner also gives the editor test the C++ helpers of raw Markdown mode (MarkdownSourceText)
# and fills the clipboard for its paste tests.
target_link_libraries(faristol-qml-tests PRIVATE Qt6::Gui Qt6::Qml Qt6::QuickTest faristol-markdownplugin faristol-markdown)
add_test(NAME faristol.fixture COMMAND faristol-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_fixture.qml")
add_test(NAME faristol.markdown-sections COMMAND faristol-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_markdown_sections.qml")
add_test(NAME faristol.artwork-catalog COMMAND faristol-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_artwork_catalog.qml")
add_test(NAME faristol.cover-contrast COMMAND faristol-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_cover_contrast.qml")
add_test(NAME faristol.markdown-editor COMMAND faristol-qml-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_markdown_editor.qml")
set_tests_properties(faristol.fixture faristol.markdown-sections faristol.artwork-catalog faristol.cover-contrast faristol.markdown-editor PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
# The editor test loads NoteStyle when its file loads, where a binding loop shows (JOPL-0182).
# QtTest cannot catch a warning logged before the first test function, so ctest does.
set_tests_properties(faristol.markdown-editor PROPERTIES FAIL_REGULAR_EXPRESSION "Binding loop detected")

qt_add_executable(faristol-connected-tests connectedtest.cpp)
faristol_add_sample_attachments(faristol-connected-tests)
target_compile_definitions(faristol-connected-tests PRIVATE FARISTOL_ATTACHMENTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/attachments"
    FARISTOL_WORD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/word" FARISTOL_VERSION_STRING="${FARISTOL_RESOLVED_VERSION}")
target_link_libraries(faristol-connected-tests PRIVATE Qt6::QuickTest Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Sql
    faristol-desktop-library faristol-markdownplugin faristol-joplin-server-fixture)
faristol_link_dbus(faristol-connected-tests)
# On macOS, watchSyncCreations reads file events from FSEvents, part of CoreServices.
if(APPLE)
    target_link_libraries(faristol-connected-tests PRIVATE "-framework CoreServices")
endif()
# The runners link the Markdown editor's static QML module. Distribution Qt builds find their
# shared QML plugins at run time, as the app does.
get_target_property(qt_library_type Qt6::Core TYPE)
if(qt_library_type STREQUAL "SHARED_LIBRARY")
    set_target_properties(faristol-qml-tests faristol-connected-tests PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
endif()
add_test(NAME faristol.connected-reader COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_connected.qml")
add_test(NAME faristol.loopback-api COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_loopback_api.qml")
add_test(NAME faristol.notebook-navigation COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_notebook_navigation.qml")
add_test(NAME faristol.search COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_search.qml")
add_test(NAME faristol.connection-actions COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_connection_actions.qml")
add_test(NAME faristol.connection-preferences COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_connection_preferences.qml")
add_test(NAME faristol.window-state COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_window_state.qml")
add_test(NAME faristol.sync-target COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_sync_target.qml")
add_test(NAME faristol.fixture-attachments COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_fixture_attachments.qml")
add_test(NAME faristol.sync-folder COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_sync_folder.qml")
add_test(NAME faristol.trash COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_trash.qml")
add_test(NAME faristol.move COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_move.qml")
add_test(NAME faristol.rename-notebook COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_rename_notebook.qml")
add_test(NAME faristol.announcements COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_announcements.qml")
add_test(NAME faristol.read-only COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_read_only.qml")
add_test(NAME faristol.configure COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_configure.qml")
add_test(NAME faristol.about COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_about.qml")
add_test(NAME faristol.cover-override COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_cover_override.qml")
add_test(NAME faristol.first-run COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_first_run.qml")
add_test(NAME faristol.scratchpad COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_scratchpad.qml")
add_test(NAME faristol.import COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_import.qml")
add_test(NAME faristol.formcard COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_formcard.qml")
add_test(NAME faristol.startup COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_startup.qml")
add_test(NAME faristol.background COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_background.qml")
add_test(NAME faristol.note-actions COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_note_actions.qml")
add_test(NAME faristol.joplin-server COMMAND faristol-connected-tests -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_joplin_server.qml")
# The style that the app sets when none is given (main.cpp).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(faristol_test_style org.kde.desktop)
else()
    set(faristol_test_style Fusion)
endif()
set_tests_properties(faristol.connected-reader faristol.loopback-api faristol.notebook-navigation faristol.search faristol.connection-actions faristol.connection-preferences faristol.window-state faristol.sync-target faristol.fixture-attachments faristol.sync-folder faristol.trash faristol.move faristol.rename-notebook faristol.announcements faristol.read-only faristol.configure faristol.about faristol.cover-override faristol.first-run faristol.scratchpad faristol.import faristol.formcard faristol.startup faristol.background faristol.note-actions faristol.joplin-server PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=${faristol_test_style}")
# These suites open Main.qml. A binding loop there may show while a test file loads, before
# QtTest can catch it, so ctest fails them on the warning (JOPL-0182, JOPL-0186).
set_tests_properties(faristol.connected-reader faristol.notebook-navigation faristol.search faristol.connection-actions
    faristol.connection-preferences faristol.window-state faristol.sync-folder faristol.trash faristol.move faristol.rename-notebook faristol.announcements faristol.read-only
    faristol.configure faristol.about faristol.cover-override faristol.first-run faristol.scratchpad faristol.import faristol.startup faristol.background faristol.note-actions faristol.joplin-server PROPERTIES
    FAIL_REGULAR_EXPRESSION "Binding loop detected")

qt_add_executable(faristol-scratchpad-storage-tests scratchpadstoragetest.cpp)
target_link_libraries(faristol-scratchpad-storage-tests PRIVATE Qt6::Test faristol-desktop-library)
set_target_properties(faristol-scratchpad-storage-tests PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
add_test(NAME faristol.scratchpad-storage COMMAND faristol-scratchpad-storage-tests)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    qt_add_executable(faristol-attachment-cache-tests attachmentcachetest.cpp)
    faristol_add_sample_attachments(faristol-attachment-cache-tests)
    target_link_libraries(faristol-attachment-cache-tests PRIVATE Qt6::Test faristol-desktop-library)
    set_target_properties(faristol-attachment-cache-tests PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
    add_test(NAME faristol.attachment-cache COMMAND faristol-attachment-cache-tests)
endif()

# Live colour scheme switching needs the KDE platform theme, a private session bus and a
# disposable kdeglobals, which color-scheme-session.sh provides.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME faristol.color-scheme COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/color-scheme-session.sh"
        "$<TARGET_FILE:faristol-connected-tests>" -input "${CMAKE_CURRENT_SOURCE_DIR}/tst_color_scheme.qml")
    set_tests_properties(faristol.color-scheme PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=org.kde.desktop"
        FAIL_REGULAR_EXPRESSION "Binding loop detected")
endif()

# The installed AppStream file, with the release entry the configure step adds (JOPL-0222).
find_program(APPSTREAMCLI appstreamcli)
if(APPSTREAMCLI)
    add_test(NAME faristol.metainfo COMMAND "${APPSTREAMCLI}" validate --no-net "${faristol_metainfo}")
endif()
# The package.json version reaches the project, the app and the AppStream file (JOPL-0222).
add_test(NAME faristol.version COMMAND "${CMAKE_COMMAND}" -DFARISTOL_SOURCE_DIR=${PROJECT_SOURCE_DIR}
    -DFARISTOL_BINARY_DIR=${PROJECT_BINARY_DIR} -DFARISTOL_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/faristol-version
    -DFARISTOL_BUILT_VERSION=${FARISTOL_RESOLVED_VERSION} -DFARISTOL_OVERRIDE=${FARISTOL_VERSION} -DFARISTOL_METAINFO=${faristol_metainfo}
    -P "${PROJECT_SOURCE_DIR}/cmake/FaristolVersionTest.cmake")
# Builds without a freedesktop icon theme bundle the Breeze icons in data/macos/breeze-icons.txt.
# The list must cover the icons that the QML asks for, and the Breeze theme found here must have them.
include("${PROJECT_SOURCE_DIR}/cmake/FaristolBreezeIcons.cmake")
faristol_find_breeze_icons()
add_test(NAME faristol.breeze-icons COMMAND "${CMAKE_COMMAND}" -DFARISTOL_SOURCE_DIR=${PROJECT_SOURCE_DIR}
    -DFARISTOL_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/faristol-breeze-icons -DFARISTOL_BREEZE_ICONS_DIR=${FARISTOL_BREEZE_ICONS_DIR}
    -P "${PROJECT_SOURCE_DIR}/cmake/FaristolBreezeIconsTest.cmake")
find_program(DESKTOP_FILE_VALIDATE desktop-file-validate)
if(DESKTOP_FILE_VALIDATE)
    add_test(NAME faristol.desktop-entry COMMAND "${DESKTOP_FILE_VALIDATE}"
        "${PROJECT_SOURCE_DIR}/data/${faristol_id}.desktop")
endif()

# The large library benchmark (JOPL-0207) generates a 2 GB sync folder and takes many minutes, so
# the dev test preset leaves out the "benchmark" label. Run it with
# `ctest --test-dir build/dev -L benchmark`, or a smaller library with
# `FARISTOL_BENCH_SCALE=0.2 ctest --test-dir build/dev -L benchmark`.
qt_add_executable(faristol-large-library-bench bench/largelibrarybench.cpp)
target_link_libraries(faristol-large-library-bench PRIVATE Qt6::QuickTest Qt6::Qml Qt6::Quick Qt6::Widgets
    Qt6::Sql faristol-desktop-library faristol-markdownplugin)
faristol_link_dbus(faristol-large-library-bench)
if(qt_library_type STREQUAL "SHARED_LIBRARY")
    set_target_properties(faristol-large-library-bench PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
endif()
find_program(PYTHON3 python3)
if(PYTHON3)
    add_test(NAME faristol.bench.large-library COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/bench/run-large-library.sh"
        "$<TARGET_FILE:faristol-large-library-bench>")
    set_tests_properties(faristol.bench.large-library PROPERTIES LABELS benchmark TIMEOUT 7200)
endif()

if(PYTHON3)
    # The faristol-api skill client: settings from an export or FARISTOL_* variables, and TLS trust.
    add_test(NAME faristol.skill-client COMMAND "${PYTHON3}" -I "${CMAKE_CURRENT_SOURCE_DIR}/faristol_skill_client_test.py")
endif()

# The macOS .icns and menu bar icon are drawn from SVGs. Each must fill its image, not sit at its
# own small size in a corner as qlmanage drew the app icon.
if(TARGET faristol-render-svg)
    add_test(NAME faristol.render-svg COMMAND "${CMAKE_COMMAND}" -DRENDER_SVG=$<TARGET_FILE:faristol-render-svg>
        -DFARISTOL_SOURCE_DIR=${PROJECT_SOURCE_DIR} -DFARISTOL_TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/faristol-render-svg
        -P "${PROJECT_SOURCE_DIR}/cmake/FaristolRenderSvgTest.cmake")
endif()
