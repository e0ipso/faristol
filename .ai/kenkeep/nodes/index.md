---
okf_version: '0.1'
---
# kenkeep Index

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.

> This index only orients you; leaves hold the durable guidance. Open at least one relevant leaf before acting.

## Subfolders
_None._

## Conventions (how we build)
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) to learn about: Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values. #settings #qml #persistence
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) to learn about: Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair. #testing #qml #qmllint
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) to learn about: Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400. #design-capture #fonts #qt6 #kde
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) to learn about: A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored. #joplin #sync #filesystem
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) to learn about: Main restores the stored or default size on start, so a width given at creation reverts to 1240 px unless the settings hold it. #testing #qml #window #settings

## Components (what exists)
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) to learn about: Test QML imports ../src directly, so QML or JS edits in src need no rebuild; C++ edits need a rebuild of the test executables. #testing #qml #build

## By topic

### #qml
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a width given at creation reverts to 1240 px unless the settings hold it.
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits in src need no rebuild; C++ edits need a rebuild of the test executables.
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #testing
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits in src need no rebuild; C++ edits need a rebuild of the test executables.
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a width given at creation reverts to 1240 px unless the settings hold it.
### #settings
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a width given at creation reverts to 1240 px unless the settings hold it.
### #build
- Open [**QML tests load product QML from src at run time**](map-qml-tests-load-product-qml-from-src.md) — Test QML imports ../src directly, so QML or JS edits in src need no rebuild; C++ edits need a rebuild of the test executables.
### #design-capture
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
### #filesystem
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
### #fonts
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
### #joplin
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
### #kde
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
### #persistence
- Open [**Read and write stored Folio settings with value() and setValue()**](practice-read-and-write-folio-settings-explicitly.md) — Stored preferences use Settings value()/setValue(); declared Settings properties write defaults back and erase stored values.
### #qmllint
- Open [**Bind harness objects to TestCase properties in QML tests**](practice-bind-harness-objects-to-testcase-properties.md) — Test QML binds harnessService and harnessFixture to TestCase properties service and fixture inside one qmllint unqualified pair.
### #qt6
- Open [**Design captures write Qt 6 font strings and check font weights**](practice-design-captures-write-qt6-font-strings.md) — Qt 6 reads the 10-field Qt 5 font string with weight 400 as Black, so captures write 16-field strings and stop unless weights are 400.
### #sync
- Open [**Joplin file sync applies a file only when its updated_time is newer**](practice-joplin-file-sync-applies-only-newer-updated-time.md) — A write to a File system sync target must advance updated_time inside the file and the mtime; an mtime-only change is ignored.
### #window
- Open [**Seed the window size in settings before a test opens Main**](practice-seed-window-size-in-settings-before-opening-main.md) — Main restores the stored or default size on start, so a width given at creation reverts to 1240 px unless the settings hold it.
