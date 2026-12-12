---
type: map
title: Journey acceptance suite
description: >-
  CTest acceptance groups drive Main offscreen over real Git merges and rebases
  with private XDG directories and an offline Git guard.
tags:
  - testing
  - acceptance
  - qml
  - offscreen
  - git
kk_schema_version: 3
kk_id: map-journey-acceptance-suite
kk_derived_from:
  - 'eafaf840-7389-45ad-aa53-003771d300c2:map:4'
kk_relates_to:
  - practice-wait-for-layout-before-clicking-offscreen-dialog-items
  - map-branch-truce-first-release-scope
  - practice-make-conflict-choices-explicit-and-reversible
  - map-mergetool-session-socket-and-real-git-parent
kk_depends_on: []
kk_confidence: high
---
[JourneyAcceptanceTests.cpp](../../../../tests/acceptance/JourneyAcceptanceTests.cpp) checks the observable acceptance examples in `PRD.md` through the real application. The CTest entries `acceptance.journeys-review`, `acceptance.journeys-handoff` and `acceptance.journeys-window` share the label `acceptance`, so `ctest -L acceptance` runs all three. Each journey stops a real merge or rebase on conflicts in a disposable repository, opens it with `SessionLoader::openRepository`, loads the real `BranchTruce` `Main` scene and drives it with mouse clicks and key events. It then compares the scene with the repository and the Git index. CTest sets `QT_QPA_PLATFORM=offscreen` and `QT_QUICK_BACKEND=software`; the window group also selects `org.kde.desktop`. Run directly, the binary needs both and exits 2 on any other platform plugin.

Before Qt starts, the process points `HOME`, `XDG_CONFIG_HOME`, `XDG_CACHE_HOME`, `XDG_DATA_HOME` and an owner-only `XDG_RUNTIME_DIR` into one temporary directory, so the recovery store and the mergetool socket never touch the real ones. A `git` wrapper first on `PATH` logs the app's arguments and refuses `fetch`, `pull`, `push`, `clone`, `ls-remote`, `remote`, `submodule` and `credential`. The fixtures call `/usr/bin/git` directly, so the log holds only the app's commands. Every journey ends with `checkOffline`, which also rejects visible text about accounts, sign-in, subscriptions, payment or license keys. The guard is a wrapper and proxy variables, with no network namespace, so a socket opened directly by Qt or a library would go unnoticed.

In Git's raw conflict output, accepting one source line already present in the result can change only its decision. Use left and Use right decide both sides of the conflict and can remove its tied marker block under the [editing command rules](../../../../src/core/EditingCommands.md). Remaining markers block Mark resolved. The journey for mixing precise line choices starts from a result the user set to the common version before launch, so the chosen replacements are visible.

The window-fit journey retains strict 1280x720 eight-row pane height and control/menu reachability requirements, and 1280x800 sidebar no-wrap rows and handoff whole-word text requirements. The sidebar's [FileRow.qml](../../../../src/ui/FileRow.qml) elides one-line path and status text; [HandoffRow.qml](../../../../src/ui/HandoffRow.qml) keeps its prose wrapped between words. Conflict actions and resolved bands sit on Result rows without adding a row or column, and source hover actions sit over the range's first row in view without reserving a column. The folded "Unresolved conflict" label elides to the space its row's actions leave, and the actions go icon-only before they reach the full label. On narrow rows the actions switch to icons while keeping their accessible names and tooltips. Actual laid-out geometry, overflow menus and page scrolling must be exercised; grid-unit formulas do not establish a measured fit. Only strict 960x540 fit has the owner's temporary waiver. Navigation to the first unresolved conflict at that size and both 1280 obligations remain required. Fit evidence must match the current controls, native fonts and layout inputs.

Use stable `objectName` locators such as `resultUseLeft-<left id>` on the Result row, `sourceUseSide-<id>`, `sourceBoth-<id>`, `sourceBothLeftFirst-<id>` and `sourceBothRightFirst-<id>` for the hover actions on an unresolved conflict's source range (`<id>` is the row's scope ID), and `choiceAccept-<line id>` inside `choiceMore-<owner id>`. `clickChoice` uses `sourceLineMenu` to open the source editor's context menu and find the named entry after layout. Public right-click, hold and keyboard routing require current runtime evidence when changed. [tests/acceptance/README.md](../../../../tests/acceptance/README.md) records the locator contract and remaining obligations. `namedButton` in [tests/fixtures/QuickScene.h](../../../../tests/fixtures/QuickScene.h) falls back to accessible names for unnamed native controls. Assert state through properties such as `checked` and distinguish unresolved conflict counts from individual line decisions.

Uncovered PRD examples and environment-dependent gaps are listed in [tests/acceptance/README.md](../../../../tests/acceptance/README.md). The redundant seven-file handoff journey was removed after a native-click timeout. Mixed outcomes and blockers remain covered by `app.session-model`, publication failures by `app.mark-resolved` and `storage.destination-writer`, and close/routing/Leave by the focused scene tests. Smaller journeys retain real Git and UI integration coverage. Automated long-file scrolling and cursor/viewport pixel-preservation scenes were also removed after viewport-readiness failures moved between cases on consecutive runs. Focused `app.connector-bands` and `app.comparison-panes` checks retain geometry, mapping and placement coverage; the existing explicit real-display cases remain available for manual verification. [The testing guidance](../../../../docs/build.md) requires a specific integration reason to retain timing-sensitive UI journeys and keeps runner-speed benchmarks outside routine CI. Raw permission enforcement remains an unprivileged storage integration concern.

The close/retry journey in [WindowJourneys.cpp](../../../../tests/acceptance/WindowJourneys.cpp) injects the real journal sync failure through [SyncFaults::JournalSync](../../../../tests/fixtures/SyncFaults.h). Its scoped `ArmedFault` remains alive until pending completion is observed; a second intended failure must be rearmed because injection is one-shot. [RecoveryLease](../../../../src/storage/RecoveryStore.cpp) owns the lifetime `session.lock`; creating an unused `journal.lock` does not fail the writer. The journey retains exact pending input, close/cancel behavior, retry outcomes and restored text assertions.

<!-- kk:related:start -->
# Related

- Related: [practice-wait-for-layout-before-clicking-offscreen-dialog-items](practice-wait-for-layout-before-clicking-offscreen-dialog-items.md)
- Related: [map-branch-truce-first-release-scope](../product/map-branch-truce-first-release-scope.md)
- Related: [practice-make-conflict-choices-explicit-and-reversible](../product/practice-make-conflict-choices-explicit-and-reversible.md)
- Related: [map-mergetool-session-socket-and-real-git-parent → map-mergetool-launcher-decisions-and-reloads](../git/mergetool/map-mergetool-launcher-decisions-and-reloads.md)
- Related: [map-mergetool-session-socket-and-real-git-parent → map-mergetool-socket-lookup-and-access](../git/mergetool/map-mergetool-socket-lookup-and-access.md)
- Related: [map-mergetool-session-socket-and-real-git-parent → map-real-git-parent-compatibility-and-fixture-isolation](../git/mergetool/map-real-git-parent-compatibility-and-fixture-isolation.md)
<!-- kk:related:end -->

<!-- kk:citations:start -->
# Citations

[1] eafaf840-7389-45ad-aa53-003771d300c2:map:4
<!-- kk:citations:end -->
