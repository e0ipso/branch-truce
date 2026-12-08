# Platform validation

This file separates installed-package observations from build-tree UI captures and physical-desktop validation. Current native CI targets Kubuntu 26.04, Fedora 44, Arch Linux and macOS arm64 (see [macOS arm64](#macos-arm64)). Headless compilation, package installation and native Qt captures do not establish Plasma, KWin, scaling or AT-SPI compatibility on a physical desktop. The older Kubuntu/Tuxedo observations below keep their original scope.

<a id="current-ci-evidence"></a>

## Recorded CI baseline

These dated observations retain their original source revision. The [CI workflow](https://github.com/e0ipso/branch-truce/actions/workflows/ci.yml) lists later runs; current development captures are recorded separately below.

[CI run 42222287914](https://github.com/e0ipso/branch-truce/actions/runs/42222287914), completed on 2026-11-06, passed the Kubuntu, Fedora and Arch desktop/package jobs for PR source `63c9b89d4348a9650e17bb603ff4164de7f84efa`. Each desktop ran 56 CTest groups with zero failures or skips, including the acceptance journeys and QML lint. The canonical Kubuntu job also built the application with syntax highlighting disabled and passed its dedicated test, 1/1. `highlighting-off/scope.json` records successful configure, build, inventory and test execution with real CTest outputs.

The canonical artifact retains 16 native captures at both heights, eight zero-difference repeat comparisons, five successful replay/integrity commands and confirmed owned cleanup. The producing merge is `1cc64d1371887b5c475b8cdf7a6fbff23d8a86c2`; its build-tree executable has SHA-256 `5655f837b144ea7b6af7a5c751b786363383a2b070e7cf6e971ad3e8bde78fec`. These repeatability results do not establish pixel parity with the HTML mockup. Inspection of all 16 original native frames confirms the balanced reading widths, sidebar insets, regular directory text and neutral source controls without a reserved action column. Native logs contain neither the earlier tooltip-wrapper assignment error nor the closed-stream reader exception.

Twelve additional original Qt scenes under `ui-scenes/` cover compact and long-message placeholders, literal diagnostic paths, earlier context and ordered-choice previews. They were inspected at their retained sizes. The stressed 960x540 scene scrolls to Technical details; literal markup remains text. Earlier/context previews retain visible keyboard selection and shared row geometry. Their JSON records `Fusion` for the review dialogs and `org.kde.desktop` for the window stress scenes; these observations do not imply the same style in every fixture. The synthetic localized prose is a stress input, not a shipped translation.

That run's documentation pair and review scenes remain historical CI evidence. Current README media comes from the local development captures below. The earlier [CI baseline](https://github.com/e0ipso/branch-truce/actions/runs/41235434979) remains historical and did not execute the highlighting-disabled desktop variant.

## Current development captures

Local development captures from 2026-11-11 use source `18d528e7350285bc9d73bf2ab5d3580e319b578d`. The native replay runs the real application in a private headless Wayland session with Breeze Light and Dark at 1280x720 and 1280x800, repeating each scene. Acceptance journeys retain the actual ordered-choice preview and earlier-context windows with offscreen Fusion controls.

The [media provenance](images/readme-media-provenance.json) records the source, executable SHA-256, producing commands, original frame hashes and encoding. The documentation pair at 1440x900 is copied unchanged from `native/720/documentation-readme/`; [its provenance](images/redesigned-comparison-provenance.json) records both originals. The GIF and MP4 are a four-state screenshot gallery with four seconds per state, rather than a continuous interaction recording.

## Historical installed-package status

| Environment | Status |
| --- | --- |
| Kubuntu 26.04 LTS desktop, Plasma session | UNAVAILABLE. No Kubuntu 26.04 machine was available. |
| Tuxedo OS 24.04 desktop, Plasma session | UNAVAILABLE. The only Tuxedo OS host is a headless server with no Plasma session, no display manager and no physical display. |
| Container of the Kubuntu 26.04 base, on the host's headless sway | Observed on 2026-10-25. 37 checks passed, 0 failed, no warning. |
| Container of the Tuxedo OS 24.04 base, on the host's headless sway | Observed on 2026-10-25. 37 checks passed, 0 failed, no warning. |

The rows that matter for compatibility are the first two, and both stay
open. The container rows show that each package installs on its own base,
that the installed program runs without the source or build tree, and what
it does on a Wayland compositor with Breeze, three scale factors and AT-SPI.

<a id="macos-arm64"></a>

## macOS arm64

The `macos` job on GitHub's `macos-latest` runner (Apple silicon) built the app, ran 79 CTest suites and passed the bundle check in a green run on the branch for the macOS port. That is the whole evidence. The run uses an offscreen Qt platform with the Fusion style. It does not show the app on a real display.

On 2026-12-08 the user reported that the `.dmg` works on an Apple silicon Mac. The report gives no macOS version and no separate observations, so Gatekeeper behavior for the unsigned image, the window under the macOS appearance settings, Retina scaling, input methods, VoiceOver and the Git that ran `git mergetool` are not recorded one by one. The Homebrew Git trust result is still unverified. Setup steps are in [mergetool.md](mergetool.md#use-it-on-macos).

## Redesign evidence still required

No installed-package UI observation exists for the current source. The 2026-10-25 package results and 2026-10-26 startup observations remain historical, with their original hashes, dates and scope.

For installed-UI validation, run the commands under [How to reproduce](#how-to-reproduce) against current packages, using a new owned output directory per target. Record the actual run date, source revision, package SHA-256, environment, command, exit status and emitted `.validation`, `.atspi` and PNG paths here. Replace pending observations only with the results that run produced.

The current native replay exercises real source-editor right-click, Menu and Shift+F10 routes after decisions, plus Undo/Redo and verified staging. The passing acceptance journeys exercise hover controls, toolbar overflow, combinations and history. Touch, physical pointer behavior and assistive-technology routing remain separate observations. Save must remain an app-only draft checkpoint; publishing and verified staging belong to Mark resolved.

The passing offscreen window journeys retain the 1280x720 eight-row and control/menu reachability assertions, 1280x800 sidebar no-wrap and handoff whole-word assertions, and the 960x540 first-undecided-region case. Only strict 960x540 full fit has an owner waiver. These logical-size results do not measure KWin output scaling or close physical Plasma/AT-SPI scope gaps.

## What was used

Host, shared by both containers:

- Tuxedo OS 24.04 (noble), kernel `7.0.0-111030-tuxedo`, rootless Docker
  29.8.2.
- sway 1.9 (`1.9-1build2`) with the wlroots headless backend: one output,
  `HEADLESS-1`, 1920x1080, output scale 1.0, no input devices and no GPU.
  Mesa fell back to software rendering. grim 1.4.0 took the screenshots
  from the host side.
- The containers connected to the host's Wayland socket
  (`/run/user/1000/wayland-1`) through a bind mount. They used their own
  D-Bus session bus, home and XDG directories, and never touched the host's.

Artifacts, built with the since-removed per-base builder from the commit that added
`qt6-wayland` to `Depends`, with no changed source paths:

| | Kubuntu 26.04 | Tuxedo OS 24.04 |
| --- | --- | --- |
| File | `branch-truce_0.1.0+kubuntu26.04_amd64.deb` | `branch-truce_0.1.0+tuxedo24.04_amd64.deb` |
| SHA-256 | `da990d279d98fd88dd8069c373889f95b1ea9092a8881cb8dd58f38e746ac07e` | `d524f8fe37d7c38da4c55b1121cab9a45f99afe34103ea29f881e77f0d0a0bdf` |
| Size | 505068 bytes | 489554 bytes |
| Container image | `branch-truce-artifact:kubuntu-26.04-target` | `branch-truce-artifact:tuxedo-24.04-target` |
| Container OS | Ubuntu 26.04.1 LTS, resolute | Ubuntu 24.04.5 LTS, noble, with only the Tuxedo OS package sources |

The container `/etc/os-release` of the Tuxedo base still names Ubuntu,
because Tuxedo's branding packages are not installed; see
[target-platforms.md](target-platforms.md#developer-os-bases).

Runtime packages after `apt-get install --no-install-recommends` of the
`.deb`:

| Package | Kubuntu 26.04 | Tuxedo OS 24.04 |
| --- | --- | --- |
| Packages added by the install | 193 | 184 |
| libc6 | 2.43-2ubuntu2.4 | 2.39-0ubuntu8.9 |
| libqt6core6t64, libqt6gui6 | 6.10.2+dfsg-7 | 6.10.2+dfsg-7~tux1 |
| libqt6qml6, libqt6quick6, qml6-module-qtquick* | 6.10.2+dfsg-3 | 6.10.2+dfsg-3~tux1 |
| qml6-module-org-kde-kirigami, qml6-module-org-kde-desktop | 6.24.0-0ubuntu1 | 6.24.0-0ubuntu1~tux1 |
| kf6-breeze-icon-theme | 6.24.0-0ubuntu1 | 6.24.0-0ubuntu1~tux1 |
| kde-style-breeze | 4:6.6.5-0ubuntu0.1 | 4:6.6.5-0ubuntu0.1~tux1 |
| git | 1:2.53.0-1ubuntu1.1 | 1:2.43.0-1ubuntu7.4 |
| qt6-wayland | 6.10.2-4 | 6.10.2-4~tux1 |

Added after the Wayland check of the closure, because a Plasma desktop has
it: `plasma-workspace` depends on `plasma-integration` in both archives. This
was read from the archive metadata, not from an installed desktop.

| Session package | Kubuntu 26.04 | Tuxedo OS 24.04 |
| --- | --- | --- |
| plasma-integration | 6.6.5-0ubuntu0.1 | 6.6.5-0ubuntu0.1~tux1 |

Validation tools, not part of the runtime closure: `libglib2.0-bin` (for
`gio launch`), `dbus-daemon`, `at-spi2-core` (2.60.4 on Kubuntu, 2.52.0 on
Tuxedo), `gir1.2-atspi-2.0`, `python3-gi` and `wtype` 0.4.

The GUI ran with `QT_QPA_PLATFORM=wayland`, `XDG_SESSION_TYPE=wayland`,
`XDG_CURRENT_DESKTOP=KDE`, `KDE_SESSION_VERSION=6`, `KDE_FULL_SESSION=true`
and `QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1`. The colour scheme came from a
`kdeglobals` made from `/usr/share/color-schemes/BreezeLight.colors` or
`BreezeDark.colors`. These variables imitate a Plasma session for Qt; they
do not provide KWin, the Plasma shell, portals or a real seat.

## How to reproduce

Build the Kubuntu release DEB as described in
[target-platforms.md](target-platforms.md#build-and-inspect-a-release-deb),
then, from a shell inside a wlroots session such as sway:

```sh
deb="$out/branch-truce_1.2.3_amd64-ubuntu26.04.deb"
tools/validate-installed-artifact.sh --target kubuntu --wayland --package "$deb" --output "$out/kubuntu"
tools/validate-installed-artifact.sh --target tuxedo --wayland --package "$deb" --output "$out/tuxedo"
```

`--target` names a row of
[packaging/validation-targets.tsv](../packaging/validation-targets.tsv): the
Kubuntu 26.04 target stage of the CI image, or Tuxedo OS 24.04 with its vendor
Qt/KDE repositories. The script builds that image, or reuses it from the
engine's layer cache. The dated runs below used the earlier per-base DEBs,
which a removed builder made with a `+kubuntu26.04` or `+tuxedo24.04` version
suffix.

Run them one after the other: both look for the same window on the
compositor. Without `--wayland` the script runs only the offscreen steps.
With `--wayland` it opens the window six times, at `QT_SCALE_FACTOR` 1, 1.5
and 2 in Breeze Light and Breeze Dark, and saves each as
`<package>-scale<factor>-<scheme>.png`. Each run writes
`<package>.validation` (the report), eight screenshots (those six, editor
input and the resolved mergetool) and `<package>.atspi` (the accessible
tree) to the output directory, and removes its container on exit. The
script header in
[tools/validate-installed-artifact.sh](../tools/validate-installed-artifact.sh)
lists the steps. [tools/atspi-probe.py](../tools/atspi-probe.py) is the AT-SPI
client it runs inside the container.

Each run took three to four minutes on this host when the script opened
four windows. The two 1.5 windows add to that. While it runs, the app's
windows appear on the compositor and take keyboard focus.

## Results

"Pass" below means the check ran on the historical package in its container and its expected outcome was observed. It does not apply to the current source revision. The real-desktop column has no observations.
These results predate the application ID change to `com.canpicasoft.branch-truce`;
the window IDs below record the IDs observed in those runs.

| Check | Kubuntu container | Tuxedo container | Real desktops |
| --- | --- | --- | --- |
| Clean install with `--no-install-recommends` | Pass | Pass | UNAVAILABLE |
| No CMake file, application QML source or build path on the system | Pass | Pass | UNAVAILABLE |
| `--version`, `--help`, `--smoke-test` from `/usr/bin` | Pass | Pass | UNAVAILABLE |
| Resource lookup: application QML from the binary, every loaded `qmldir` and plugin owned by a package | Pass, 23 `qmldir` and 30 plugins | Pass, 23 `qmldir` and 30 plugins | UNAVAILABLE |
| `gio launch` of the installed desktop entry, offscreen | Pass | Pass | UNAVAILABLE |
| Plasma menu or KRunner launch | Not run | Not run | UNAVAILABLE |
| Real `git mergetool`, launcher starts the GUI, GUI killed: `MERGED` restored, path unmerged | Pass, Git 2.53.0 | Pass, Git 2.43.0 | UNAVAILABLE |
| Real `git mergetool` on Wayland: typed result, Mark resolved, Confirm resolution, Git stages the reviewed bytes, session reports 1 resolved | Pass | Pass | UNAVAILABLE |
| Wayland with the package's closure only, `--smoke-test` | Pass | Pass | UNAVAILABLE |
| Wayland with `plasma-integration` added, desktop-entry launches | Pass, `xdg_shell` | Pass, `xdg_shell` | UNAVAILABLE |
| Window `app_id` matches the desktop entry | Pass, `local.branch_truce.BranchTruce` | Pass, `local.branch_truce.BranchTruce` | UNAVAILABLE |
| `QT_SCALE_FACTOR=1`, Breeze Light and Breeze Dark | Pass | Pass | UNAVAILABLE |
| `QT_SCALE_FACTOR=1.5`, Breeze Light and Breeze Dark | Pass, fits 1920x1080 | Pass, fits 1920x1080 | UNAVAILABLE |
| `QT_SCALE_FACTOR=2`, Breeze Light and Breeze Dark | Pass, fits 1920x1080 and scrolls; was clipped before the minimum size was lowered | Pass, fits 1920x1080 and scrolls; was clipped before the minimum size was lowered | UNAVAILABLE |
| Plasma output scaling (KWin fractional or integer scale) | Not run | Not run | UNAVAILABLE |
| Editor input through the Wayland virtual keyboard, accented letters | Pass | Pass | UNAVAILABLE |
| Composed input through an input method (IBus, Fcitx 5, dead keys) | Not run | Not run | UNAVAILABLE |
| Accessibility metadata over AT-SPI | Pass | Pass | UNAVAILABLE |
| Orca or another screen reader | Not run | Not run | UNAVAILABLE |
| Physical display, GPU rendering, pointer and touch input | Not run | Not run | UNAVAILABLE |

### Install, layout and resources

The `.deb` installed on its own base with no extra package sources. After
the install, `find / -xdev` found no `CMakeCache.txt`, `CMakeLists.txt`,
`Main.qml`, `ComparisonView.qml`, `/work` or `branch-truce-*` build
directory. With `QML_IMPORT_TRACE=1` and `QT_DEBUG_PLUGINS=1`, the smoke
test loaded the `BranchTruce` module from the binary's `qrc:/qt/qml/`
resources. It loaded 23 `qmldir` files and 30 plugins from the file system,
all under `/usr/lib/x86_64-linux-gnu/qt6`, and `dpkg-query -S` found an
installed package for each. These runs predate the app's own style
selection, described under "Wayland, scaling and theme", so with no platform
theme they loaded the Fusion Qt Quick Controls style. The offscreen checks in
[tests/app/ThemeTests.cpp](../tests/app/ThemeTests.cpp) now select the style
and icon themes the way the app does before they load the window, on the build
tree rather than the installed package.

The desktop entry's `Exec=branch-truce %f`, started by `gio launch` with the
repository as its argument, ran `/usr/bin/branch-truce /tmp/bt-repo`, which
opened the session and created its mergetool socket. A Plasma menu, KRunner
or a file manager launch was not available.

### Mergetool handoff with real Git

The Git configuration is the one in
[mergetool-launcher.md](mergetool-launcher.md#tested-with-a-real-parent),
with the launcher at `/usr/bin/branch-truce`. On both bases,
`git mergetool --tool truce` ran the installed launcher, which started the
installed GUI with `--mergetool-path` and attached `tracked.txt`.

- When the GUI was killed with SIGTERM, `git mergetool` exited 1, `MERGED`
  had its launch bytes again and the index still had three stages.
- On Wayland, the result was replaced with `merged é ü` and a newline,
  then Mark resolved and Confirm resolution were pressed through AT-SPI.
  `git mergetool` exited 0. The index held blob
  `23a7d88d743520a735939b41fd8f0ea5ee330b56` at stage 0, which is
  `git hash-object` of the typed text, and the session's progress text
  showed one file resolved. The check looks for a showing accessible object
  whose name contains "1 resolved", so the words around the count and the
  place the progress text appears do not matter.

### Wayland, scaling and theme

With only the package's closure, `branch-truce --smoke-test` on Wayland
exited 0 on both bases. The package depends on `qt6-wayland`, which ships the
shell integrations. Before it did, the same check aborted with exit status
134: Qt found the `wayland` platform plugin, which `libqt6waylandclient6`
ships, but no shell integration:

```text
qt.qpa.wayland: No shell integration named "xdg-shell" found
qt.qpa.wayland: Loading shell integration failed.
```

A Plasma install brought `qt6-wayland` through `plasma-workspace`, but a
minimal or non-Plasma Wayland session could not start the app. The check now
fails the run if the closure alone cannot start on Wayland. With
`plasma-integration` added, every desktop-entry launch opened an `xdg_shell`
window whose `app_id` matched the desktop entry. sway tiled it to the full
1920x1080 output.

In the 2026-10-25 package runs, Breeze Light and Breeze Dark both applied. On both bases the historical screenshots show
Breeze-styled controls in the light and the dark palette; this was checked by
looking at the screenshots, not by tracing which style plugin loaded. The colour
scheme was set before launch; switching it while the app runs was not
tested.

The build tree now has automated checks for the theme, in
[tests/app/ThemeTests.cpp](../tests/app/ThemeTests.cpp) under the ctest label
`ui`. `ui.theme-roles-dark` and `ui.theme-roles-light` write the BreezeDark or
BreezeLight `kdeglobals` into a private config, render the window offscreen
under `org.kde.desktop` and compare the sidebar and the four panes with the
scheme's View background. `ui.theme-icons` checks that every icon name in
`src/ui` resolves with Breeze as the fallback theme, and `ui.theme-cues` that
every coloured line has a gutter glyph. They skip, rather than pass, when the
host lacks the KDE style, the colour schemes or the Breeze icons.

Since then `src/app/main.cpp` picks the Qt Quick Controls style itself,
before it loads the window. If `QT_QUICK_CONTROLS_STYLE` is set, Qt uses that
style. Otherwise the app looks for `org/kde/desktop/qmldir` in the QML import
paths. When it finds one it selects `org.kde.desktop`, with Fusion for any
control that style lacks, and when it does not it selects Fusion. It also
sets `breeze` as the fallback icon theme, because outside Plasma no platform
theme names one. When the platform names no icon theme at all, it names
`hicolor`, as Qt does on xcb and Wayland. The icon notes below say why.

This was checked on 2026-10-26 on the development host (Tuxedo OS,
`qml6-module-org-kde-desktop` 6.24.0) outside Plasma: headless sway, no
`QT_QPA_PLATFORMTHEME`, private XDG directories and a merge with one
conflicted file. `QML_IMPORT_TRACE=1` during `--smoke-test` showed which style
module loaded:

| Condition | Style loaded |
| --- | --- |
| `QT_QUICK_CONTROLS_STYLE` unset | `org.kde.desktop` |
| `QT_QUICK_CONTROLS_STYLE=Material` | Material |
| `org.kde.desktop` left out of the import path through a `qt.conf` | Fusion |

Every run reached the `ready` state. Before the change, the unset case loaded
Fusion.

The KDE style reads its colours through KColorScheme, and the
`org.kde.desktop` plugin links `libKF6ColorScheme.so.6` itself, so the app
does not link `KF6::ColorScheme`. With a `kdeglobals` copied from
`BreezeDark.colors` into the private `XDG_CONFIG_HOME`, a grim capture of the
Wayland window has a dark background, RGB 32,35,38 against 239,240,241
without it.

Setting `KDE_COLOR_SCHEME_PATH` in the environment does nothing, before or
after the change. The capture with it pointing at `BreezeDark.colors` matched
the light capture pixel for pixel. KF6 reads that name only as an application
property, which `KColorSchemeManager` sets for apps that offer their own
scheme picker. Branch Truce has none, so its colours come from `kdeglobals`.

With the `hicolor` theme sway gives Qt, `QIcon::fromTheme("document-save")`
returned a null icon without the fallback and a real one with `breeze`. A
small Qt program making the same calls checked this, not the app itself.
A real Plasma session and the Kubuntu base were not part of this check.

The `offscreen`, `minimal` and `vnc` platforms name no icon theme. When
`XDG_CURRENT_DESKTOP` is also unset, Kirigami's controls plugin (6.24,
`src/controls/kirigamicontrolsplugin.cpp`) sets the theme to
`breeze-internal` and replaces the search path with its own QML directory
and `:/../icons`. The host's Kirigami packages install no `breeze-internal`
theme, and the system icon directories are no longer on the path, so the
`breeze` fallback finds nothing and `QIcon::fromTheme("document-save")` is
null. Kirigami does this only while the theme name is empty, so the app
names `hicolor` before it loads the window. Kirigami then only adds its own
directory to the fallback path, and lookups go through `hicolor` to
`breeze`, as they already did on xcb and Wayland. Two other routes were
rejected. Making `breeze-internal` resolvable would take a resource theme that
inherits Breeze plus a link to KF6BreezeIcons, because the replaced search
path holds no system directory. Setting `XDG_CURRENT_DESKTOP` would claim a
desktop that is not running.

This was checked on 2026-10-26 on the development host with the real binary
and the appearance probe from `tests/fixtures/AppearanceProbe.cpp`, private
XDG directories and no inherited environment:

| Platform, `XDG_CURRENT_DESKTOP` | Theme before | `document-save` before | Theme after | `document-save` after |
| --- | --- | --- | --- | --- |
| `offscreen`, unset | `breeze-internal` | null | `hicolor` | resolves |
| `minimal`, unset | `breeze-internal` | null | `hicolor` | resolves |
| `vnc`, unset | `breeze-internal` | null | `hicolor` | resolves |
| `offscreen`, `GNOME` | empty | resolves | `hicolor` | resolves |
| `wayland` (headless sway), unset | `hicolor` | resolves | `hicolor` | resolves |
| `xcb` (Xwayland), unset | `hicolor` | resolves | `hicolor` | resolves |

`ctest -R '^app\.startup-appearance$'` covers the unset `offscreen` case and
fails with the `hicolor` line removed from `src/app/main.cpp`.

A theme the platform names stays: on Wayland the app kept `breeze` with
`QT_QPA_PLATFORMTHEME=kde` and `XDG_CURRENT_DESKTOP=KDE`, and `Adwaita` with
`QT_QPA_PLATFORMTHEME=gtk3`. `document-save` resolved in both.

The historical scaling observations used `QT_SCALE_FACTOR` on a 1920x1080 headless sway output, rather than KWin output scaling. At factor 2 the older 1000x760 minimum clipped the toolbar and result. The earlier comparison used `46e0801` as its before revision; a later historical 900x500 minimum allowed work-area scrolling. Those values are not the current minimum: `src/ui/Main.qml` now uses 48 by 28 native grid units, which vary with the desktop font and theme. `ComparisonView.qml` requests an eight-row minimum for each main text pane, and the page can scroll when the work area's minimum exceeds its viewport. Toolbar actions use native overflow menus rather than an extra wrapping button row.

| Historical `QT_SCALE_FACTOR` on 1920x1080 | Logical size | Recorded observation on the earlier layout |
| --- | --- | --- |
| 1.5 | 1280x720 | Fit without scrolling, with about nine pane lines in the short single-file fixture. |
| 2 | 960x540 | Fit the width with a page scroll bar; only the top of the page was captured and scrolling was not exercised. |

The 150% observations predated the package's `qt6-wayland` dependency and the validator's factor-1.5 capture loop. Those runs reported 36 passed, 0 failed and 1 warning per base, the warning being closure-only Wayland startup. The 37-check runs in the status table are separate later observations. Neither run is evidence for the current layout.

The installed theme and scaling matrix still needs fresh package observations with dated results and artifact paths. The strict 960x540 fit waiver supplies no measured full-fit pass. A live theme switch, 125% scaling and real-desktop pointer/assistive-technology behavior remain unobserved.

### Editor input

The result editor received focus through AT-SPI `grabFocus`. `wtype` then
sent Ctrl+A, `merged é ü` and Return through the Wayland virtual keyboard
protocol, and AT-SPI read back `merged é ü` followed by a paragraph
separator. Undo became available, so the app took the keys as edits. `wtype`
uploads a new keymap on every run, and without a delay the app missed the
first characters; the script waits 400 ms after the upload. That is a
property of the test tool, not of the app.

This is keyboard input with accented keysyms, not composed input. No input
method framework ran and sway had no input method, so preedit text, dead
keys and the app's `inputMethodComposing` guard on Save and Mark resolved
were not exercised.

### Accessibility metadata

Over AT-SPI, on the container's own bus, the app exposed 113 objects on
both bases. The named controls the script checks were present: the Mark
resolved and Save buttons, the Editable result and Passage search text
fields, the Search scope combo box, the Wrap lines check box and the
`tracked.txt` list item. Every button had a name. Every text field that was
showing had a name, and the source panes reported the read-only state.
Buttons offered the Press and SetFocus actions, and Press worked. Other
observations:

- The editable result implements the AT-SPI Text interface, but not
  EditableText. Line breaks come back as U+2029 paragraph separators.
- Read-only text panes report both the editable and the read-only state.
- The role name of a button is `push-button` with AT-SPI 2.52 (Tuxedo) and
  `button` with AT-SPI 2.60 (Kubuntu).

No screen reader ran, so it is unknown what Orca announces, in what order,
or whether focus changes are spoken.

### Other observations

After the resolved handoff, the selected file showed "Written and resolved."
and, under it, "Waiting for Git to launch this path. It is not resolved."
The second line contradicted the first, because its visibility in
`src/ui/Main.qml` did not depend on the selected file's state. The label is now
hidden once Git has staged a result for the selected file, and paths Git has
not launched still show it. The acceptance suite contains both cases offscreen with real `git mergetool`. Its current-revision results and a fresh installed-package run remain required.

### Organization name

The app sets an organization domain (`canpicasoft.com`) and no organization
name. `KAboutData::setApplicationData` sets the domain only, and KDE
applications that use it keep their data under `~/.local/share/<app>`. The
name would add nothing: the desktop entry, the application ID and the
mergetool intake path do not use it. On Linux Qt does put it into
`QStandardPaths::AppLocalDataLocation`, so setting one moves that directory,
and with it the recovery journals of earlier runs.

`recoveryRoot()` in `app/AppPaths.h` no longer reads `AppLocalDataLocation`. It is
`GenericDataLocation` plus `/Branch Truce/recovery/v1`, which is the path the
app already used with no organization name, so stores written by earlier
builds are found where they are and nothing is moved. A later change that sets
an organization name leaves the root alone. `app.session-recovery` pins both: the
root, and a store written at the earlier path with an organization name set.

### QApplication and the KDE style

The close guard for pending recovery input is now a Kirigami prompt in
`src/ui/Main.qml`, so the app shows no Qt Widgets dialog. It still starts a
`QApplication` and links Qt6::Widgets, because the `org.kde.desktop` style needs
them. Its private plugin `libqqc2desktopstyleplugin.so` links `libQt6Widgets`
and calls `QApplication::style()`, `QApplication::palette()` and
`QApplication::font()`.

A build that started a `QGuiApplication` instead still loaded the style.
`app.startup-appearance` passed, since it checks only the style name. The
`tools/preview-app.sh` capture on the headless sway output showed the
difference. Every button and menu label drew its mnemonic underline, and the
combo box and toolbar menu arrows changed shape. Under `QApplication` neither
happens. Dropping Qt6::Widgets would need a style that does not draw through
`QStyle`.

## What would close the real-desktop rows

On each real desktop: install the artifact with `apt` from the file, record
`/etc/os-release`, `plasmashell --version`, `kwin_wayland --version` and the
installed Qt/KDE package versions, then repeat the matrix above in a Plasma
Wayland session. That means launching from the application menu, using
KWin output scales of 100%, 150% and 200%, switching between Breeze Light
and Dark while the app runs, typing composed text through IBus or Fcitx 5,
and having Orca read the conflict view. Record any failure as found.
