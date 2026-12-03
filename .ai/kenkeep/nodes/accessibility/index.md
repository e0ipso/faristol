# kenkeep Index: accessibility

↑ Parent: [kenkeep](../index.md)

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) to learn about: Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp. #accessibility #orca #testing #headless
- Open [**Give & accelerator buttons an accessible name; mark them only while enabled**](practice-name-accelerator-buttons-for-accessibility.md) to learn about: Qt Quick gives a button with & marks an empty accessible name and keeps the enabled state its accelerator had at registration. #qml #accessibility #orca #shortcuts
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) to learn about: A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it. #qml #accessibility #fonts #kde

## Components (what exists)
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](map-announcer-speaks-status-text-that-stays-shown.md) to learn about: src/Announcer.qml speaks a target's name via the shared AnnouncementQueue; same-turn messages join, and text cleared in one turn is never spoken. #accessibility #orca #qml

## By topic

### #accessibility
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](map-announcer-speaks-status-text-that-stays-shown.md) — src/Announcer.qml speaks a target's name via the shared AnnouncementQueue; same-turn messages join, and text cleared in one turn is never spoken.
- Open [**Give & accelerator buttons an accessible name; mark them only while enabled**](practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name and keeps the enabled state its accelerator had at registration.
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #orca
- Open [**Announcer speaks status text that stays shown past one event-loop turn**](map-announcer-speaks-status-text-that-stays-shown.md) — src/Announcer.qml speaks a target's name via the shared AnnouncementQueue; same-turn messages join, and text cleared in one turn is never spoken.
- Open [**Give & accelerator buttons an accessible name; mark them only while enabled**](practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name and keeps the enabled state its accelerator had at registration.
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) — Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp.
### #qml
- Open [**Seed the window size in settings before a test opens Main**](../qml-testing/practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a size given at creation reverts unless the settings hold both width and height.
- Open [**QML tests load product QML from src at run time**](../qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](../qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #fonts
- Open [**Design captures write Qt 6 font strings and check font weights**](../design-capture/practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
### #headless
- Open [**Run Orca checks with a null audio sink and a forced stop**](practice-run-orca-checks-with-a-null-audio-sink-and-forced-stop.md) — Headless Orca checks need speech-dispatcher on libao's null driver, SIGKILL after SIGTERM, and speech assigned to phases by timestamp.
### #kde
- Open [**Show help text in a focusable Label, not a TextEdit**](practice-show-help-text-in-a-focusable-label.md) — A TextEdit ignores the theme control font; help text uses a Label with activeFocusOnTab so keyboard and Orca users can reach it.
- Open [**Build FormCard settings rows from AbstractFormDelegate with real controls**](../qml-ui/practice-build-formcard-settings-rows-from-abstractformdelegate.md) — Stock FormCard spin/combo delegates leave the control unnamed; Setting rows hold real named controls.
- Open [**Wait one frame before focusing an InlineMessage action button**](../qml-ui/practice-wait-a-frame-before-focusing-an-inlinemessage-action.md) — Kirigami InlineMessage places its action buttons (ActionToolBar) on the next frame; focus them after frameSwapped.
### #shortcuts
- Open [**QML tests run on Qt's offscreen platform**](../qml-testing/map-qml-tests-run-on-the-offscreen-platform.md) — ctest runs QML tests with QT_QPA_PLATFORM=offscreen: an 800 x 800 px screen, and StandardKey.Preferences is not KDE's Configure key.
- Open [**Give & accelerator buttons an accessible name; mark them only while enabled**](practice-name-accelerator-buttons-for-accessibility.md) — Qt Quick gives a button with & marks an empty accessible name and keeps the enabled state its accelerator had at registration.
### #testing
- Open [**QML tests load product QML from src at run time**](../qml-testing/map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits need no test rebuild; C++ edits and the app binary used by design captures do.
- Open [**Bind harness objects to TestCase properties in QML tests**](../qml-testing/practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
- Open [**Simulate file drops in QML tests with fixture.dragFiles**](../qml-testing/practice-simulate-file-drops-with-the-harness-dragfiles.md) — QML tests drop files through the C++ harness fixture.dragFiles, which sends real drag enter, move and drop events to the window.