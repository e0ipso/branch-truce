# Build Branch Truce

The build separates `branch_truce_core`, `branch_truce_controller`,
`branch_truce_git`, `branch_truce_storage`, `branch_truce_ui`, and the
`branch-truce` executable. The core uses C++20 and the standard library without
Qt or platform I/O. The controller includes object targets for session,
recovery, publication, mergetool and highlighting code. Git provides constrained
asynchronous inspection and conversion, and storage provides lossless text
codecs. See the [supported conversion envelope](text-conversion.md).
[ui-design.md](ui-design.md) describes the window, and the
[README](../README.md#use-it) describes Save, Mark resolved and the handoff.

## Machine provisioning

Run on Tuxedo OS 24.04 with its vendor Qt/KDE repositories, or Kubuntu 26.04:

```sh
./tools/provision-debian.sh --dry-run
sudo ./tools/provision-debian.sh --install
./tools/provision-debian.sh --check
```

The script installs only missing packages. Repeated runs with all packages
installed exit successfully without calling apt or changing the system.
`--dry-run` uses apt simulation when packages are missing. Provisioning requires
network access; building and running the installed application do not.
Do not call provisioning from worktree preparation. Agents prohibited from
system changes must report missing packages to the environment owner.

CMake >= 3.28, a GCC 13.3-compatible C++20 compiler, Make and Git >= 2.43
are required. Desktop configuration checks ECM, Qt Core/Gui/Widgets/Network/Qml/Quick/
QuickControls2, KF6 Kirigami and KF6 SyntaxHighlighting. Qt Widgets supplies the
QApplication bootstrap for desktop controls; the interface is Qt Quick/Kirigami.
The current API floor is Qt 6.6 and KF6 6.0, below the selected reference stack
Qt 6.10.2/KF6 6.24.
Stock Ubuntu noble's Qt 6.4 cannot build the desktop target. Do not substitute
stock packages for Tuxedo's vendor packages. A user-owned prefix through
`CMAKE_PREFIX_PATH` can supply compatible Qt/KDE packages, but it must keep
their ABI and runtime modules consistent.

## Configure, build and test

From any checkout, run these commands. Each preparation checks shared tools
and configures that checkout; it never installs packages.

```sh
./tools/prepare-worktree.sh desktop
cmake --build build/desktop --parallel 2
ctest --test-dir build/desktop --parallel 2 --output-on-failure

./tools/prepare-worktree.sh core
cmake --build build/core --parallel 2
ctest --test-dir build/core --output-on-failure

./tools/prepare-worktree.sh sanitize
cmake --build build/sanitize --parallel 2
ctest --test-dir build/sanitize --output-on-failure

/usr/bin/env -i PATH=/usr/bin:/bin LC_ALL=C /bin/bash tools/check-shell-syntax.sh
tools/check-shell-lint.sh
tools/check-format.sh
tools/check-tidy.sh build/desktop
```

`tools/check-shell-lint.sh` runs the ShellCheck that `tools/shellcheck.txt` pins
over the packaging and tooling scripts, at warning severity. In the scripts
under `tools/` and `packaging/`, a `fail` function records a failed check and
the run goes on; `die` stops it.
`tools/check-format.sh` and `tools/check-tidy.sh` need the pinned clang tools of
`tools/clang-tools.txt` (`python3 -m pip install --require-hashes -r
tools/clang-tools.txt`). `check-format.sh --fix` rewrites the sources;
`check-tidy.sh` reads `compile_commands.json` from a configured and built tree
and takes the number of parallel jobs as an optional second argument. CI runs
the shell syntax, shell lint and format checks; run clang-tidy before asking
for review.

The QML lint target fails on any qmllint warning, because
`src/ui/.qmllint.ini` sets `MaxWarnings=0`. The desktop CTest run includes it
as `ui.qmllint`, so a complete CTest run invokes lint once. For lint alone, use
`cmake --build build/desktop --target branch_truce_ui_qmllint`.

`.ai/sift/config/worktree-setup` runs `./tools/prepare-worktree.sh desktop` for
each new worktree. CI checks that a fresh checkout stays clean after the core
and sanitizer preparation, build and CTest.

Two independent desktop tests may overlap. `install.prefix`, `ui.qmllint`
and `performance.workloads` have `RUN_SERIAL`.
Do not run a second build or CTest process against that build tree concurrently.
Run GUI/permission tests as an unprivileged user; retain reported skips as skips.

Keep routine tests focused on observable behavior and deterministic state changes.
Remove timing-sensitive journeys when focused tests already cover their contracts.
Retain a UI journey only when it catches a specific integration defect that lower-level
tests cannot catch. Do not use shared-runner latency as a correctness assertion;
run `benchmark-highlighted-editor` explicitly on a controlled host instead.

Every app, ui, acceptance and Git CTest entry runs through `tests/with-private-xdg.sh`; no suite
redirects those directories itself. It gives them a private `HOME` and XDG directories, removes
them afterwards, and fails the entry if the run created anything under
`<data home>/Branch Truce/recovery` of the invoking user, so a test run never adds
sessions to the recovery list of the developer's installed app. The data home is
`XDG_DATA_HOME` when it is absolute, otherwise `$HOME/.local/share`. An entry that
reports that failure while the app is open elsewhere may be seeing a session the
developer started; rerun it with the app closed. `lifecycle.private-xdg-isolation`
checks the wrapper against a stand-in data directory.

Preparation enables `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion`
and `-Werror` for project C++ targets. Direct CMake users can set
`BRANCH_TRUCE_WARNINGS_AS_ERRORS`, `BRANCH_TRUCE_SANITIZERS`,
`BRANCH_TRUCE_BUILD_DESKTOP` and `BUILD_TESTING` explicitly. Sanitizers enable
AddressSanitizer and UndefinedBehaviorSanitizer with frame pointers. The default
sanitizer preparation tests the core without Qt, and CI runs it as
`./tools/prepare-worktree.sh sanitize` followed by the build and CTest above.
Desktop sanitizers can be configured separately with both desktop and
sanitizer options ON; no preparation mode or CI job runs that configuration.

`BRANCH_TRUCE_SYNTAX_HIGHLIGHTING` defaults to ON. A desktop configuration then
requires KF6SyntaxHighlighting 6.0 or later (`libkf6syntaxhighlighting-dev`) and
stops with an error naming that package when it is missing. Set the option OFF to
build the desktop app without syntax highlighting; the panes then show plain
text. Each pane still gets a plain `PaneHighlighter` for decorations, and the
`app.syntax-highlighting` test checks that it stays attached.

CTest includes the core build canary, revisioned session tests, correspondence
command fixtures and CLI guards. Desktop builds also test the Qt session model,
the asynchronous Git adapter in temporary repositories, and the accepted editor
fixture. The shared C++ harness reports case, assertion, failure and skip counts.
The Git test runs its deadline case with a 300 ms deadline and has a 90-second
suite timeout. Its scripted executables live outside the temporary repositories.

Set `BRANCH_TRUCE_TEST_FILTER` when starting a test binary to select cases by
name substring. Git fixtures likewise choose `BRANCH_TRUCE_TEST_GIT` and `PATH`
from the launch environment; later changes inside a case do not retarget them.
These settings use Linux's [initial process environment](https://man7.org/linux/man-pages/man5/proc_pid_environ.5.html).
The harness fails if it cannot read that snapshot. Binaries using the harness's
argument parser also accept `--filter` and `--list`.

The desktop startup canary loads the embedded QML and Kirigami with offscreen
software rendering, then waits for repository discovery and file loading. The
executable accepts `--smoke-test` to print a `BRANCH_TRUCE_SESSION=` JSON record and
exit after startup settles, including an unsupported or invalid selection. Its
exit code checks window loading; the record describes session opening separately.
The startup canary has a 30-second timeout. Startup does not report an assertion count.

Launch directly into a repository's current merge or rebase with
`build/desktop/src/app/branch-truce /path/to/repository`. A subdirectory selects
its containing worktree; omitting the directory uses the current directory.
Discovery verifies the operation and source identities locally. Unsupported
operations and files remain visible with an explanation, and unreadable files
never appear as empty supported results. Startup does not change the worktree or
index. The session uses no account or network and covers the conflicts present at
launch. Continue and commit in the usual Git workflow. `branch-truce --mergetool`
is the blocking parent launcher. [mergetool.md](mergetool.md) gives the tested
Git configuration, and [the mergetool launcher note](mergetool-launcher.md)
records its transport, lifecycle and the behaviours tested with a real parent.

Build directories are disposable. The default root `build/` directory is ignored
by Git. An optional second absolute argument to `prepare-worktree.sh` places
generated files outside the checkout.

## Native CI and release packages

The single `kde` matrix in `.github/workflows/ci.yml` checks out the selected
revision and runs the complete desktop, CTest, install-prefix and native package
lifecycle once for each of `kubuntu-deb`, `fedora-rpm` and `arch-pkg`. PRs and
main pushes without a release validate the repository version. Release-producing
main pushes select the semantic-release candidate before compilation. Analysis
errors fail selection. Publishing waits for lightweight checks and every matrix
leg, then verifies the exact three packages and manifests for version, native
metadata, revision, workflow run and SHA-256 before changing release metadata.
It publishes the validated bytes. PR jobs have read-only contents access;
superseded runs cancel only for the same PR. Main publishing remains serialized.

With Docker available, run the same pipeline locally:

```sh
BRANCH_TRUCE_COMPILER_CACHE="$HOME/.cache/branch-truce/compiler" \
  packaging/scripts/container-check.sh --format all --version 1.2.3 --output /tmp/branch-truce-packages
# Or select one format. For a verified downloaded predecessor:
packaging/scripts/container-check.sh --format fedora-rpm --version 1.2.3 \
  --previous-package /absolute/path/to/previous.rpm --output /tmp/branch-truce-rpm
packaging/scripts/package-info.sh --format arch-pkg --version 1.2.3
```

`CONTAINER_ENGINE` selects another compatible engine. Image preparation needs
network access. Installed-target checks mount only helper/branding inputs and
package files, with no application source, build tree or compiler cache. They
check native metadata, declared dependencies, integrity, installed version and
smoke loading, upgrade and removal; Debian also checks purge. Compilation runs
as an unprivileged user where required. Baselines record resolved compiler,
Qt/KDE, Git and native package-tool versions. A pinned base does not freeze the
repositories consulted during image preparation.

CI selects a strictly older platform-matching published predecessor and verifies
its label, size and SHA-256. Unavailable releases/assets visibly fall back to a
real synthetic `0.0.0` build and upgrade. A corrupt downloaded asset fails.
Candidate packages alone enter the release staging directory. Raw output also
contains `previous/`, CTest reports under `tests/<format>/`, compiler statistics
under `cache/<format>/`, and actual container logs/statuses under `containers/`.
Diagnostic artifacts retain these separately from release assets, including on
failure. Preserve those records when investigating a client disconnect; a host
shell status does not replace the actual container exit status.

### Compiler and dependency-image caches

`BRANCH_TRUCE_COMPILER_CACHE` is an optional absolute host directory. The runner
mounts its format/architecture/image-input subtree only into compilation stages.
Actual image IDs further separate toolchains, with independent namespaces for
Debug, install-prefix Release and each native distro configuration. Candidate
and synthetic predecessor builds share the native namespace while version
inputs still invalidate affected compilations. ccache enforces a 2 GB total
limit per mounted subtree across those namespaces. Safe source/debug prefix
maps allow disposable paths to change; normal compiler/header correctness checks
remain enabled. Missing ccache or an unwritable directory uses direct compilation.
The actual compilation user must pass a write/remove probe before caching starts.

Workflow restores use `compiler-v1-<format>-<arch>-<image-inputs>-`, independent
of source revision, and save with a fresh SHA/run/attempt suffix only after the
complete build/check step succeeds. GitHub keeps PR saves in their merge-ref
scope. The separate `BRANCH_TRUCE_KDE_CI_IMAGE_CACHE` directory stores dependency
image archives. CI refreshes image inputs using the selected commit's ISO week;
set `BRANCH_TRUCE_KDE_CI_REFRESH` locally to invalidate dependency layers.
Caches never replace tests or clean installed-runtime checks.

Each compilation records hits, misses and uncacheable calls in separate `.stats`,
`.summary`, `.config` and raw log files. Debug and install-prefix records live
under `tests/<format>/cache/`; native predecessor and candidate records live
under `cache/<format>/`. Debian and Fedora use distro flags, not CMake
RelWithDebInfo; Arch uses None. The install-prefix build remains Release.
Actual GitHub cross-run cache reuse, cancellation and publication require a
post-rollout workflow observation. Local compiler hits alone do not measure a
hosted-run speedup.

## Build on macOS

The macOS build runs on Apple silicon and uses KDE Craft for Qt and KDE
Frameworks. Craft is pinned in
[CraftSettings.ini](../packaging/macos/CraftSettings.ini) and
[craft-packages.txt](../packaging/macos/craft-packages.txt). The `macos` job in
`.github/workflows/macos-build.yml` runs the same three scripts. `ci.yml` calls
that workflow on every run, and `macos-backfill.yml` calls it for a release
that went out without its image:

```sh
packaging/macos/craft.sh --root <dir>
packaging/macos/ci-build.sh --craft-root <dir>/macos-clang-arm64 --build-dir <build> [--version <semver>]
packaging/macos/make-dmg.sh --app "<build>/src/app/Branch Truce.app" \
  --craft-root <dir>/macos-clang-arm64 --out-dir <out> [--version <semver>] [--require-signing]
```

- `craft.sh` makes the Craft root.
- `ci-build.sh` builds with `-k` and runs CTest as a non-root user.
- `make-dmg.sh` runs `macdeployqt`, checks the bundle against
  [runtime-modules.txt](../packaging/runtime-modules.txt) plus `libKirigami` and
  `libKF6SyntaxHighlighting`, and writes `branch-truce-<version>-arm64.dmg`.
  It signs, notarizes and staples the image only when all six `APPLE_*` values
  are set, then checks it with `codesign --verify`, `spctl --assess` and
  `xcrun stapler validate`. Without them it prints `Signing skipped`, or fails
  when `--require-signing` is given.

### macOS signing

Runs that publish a release attach the `macos` job to the `macos-signing`
GitHub environment and pass `--require-signing`, so a missing value or a failed
signature fails the release and uploads no image. Pull requests and runs that
publish nothing do not get the environment and make an unsigned image.

| Name | Kind | Value |
| --- | --- | --- |
| `APPLE_CERTIFICATE_P12_BASE64` | secret | Base64 of the Developer ID Application certificate and key |
| `APPLE_CERTIFICATE_PASSWORD` | secret | Password of that `.p12` export |
| `APPLE_ID` | secret | Apple ID used for notarization |
| `APPLE_APP_SPECIFIC_PASSWORD` | secret | App-specific password of that Apple ID |
| `APPLE_SIGNING_IDENTITY` | variable | `Developer ID Application: <name> (<team ID>)` |
| `APPLE_TEAM_ID` | variable | Apple Developer team ID |

Restrict the environment's deployment branches to `main`, and do not store these
values as repository secrets. The job in `macos-build.yml` names the
environment, but a called workflow gets an environment secret only when its
caller passes it. So `ci.yml` and `macos-backfill.yml` pass the four secrets by
name. Without them every secret is empty and a publishing run fails. Create the `.p12` value with
`base64 -w0 certificate.p12` on Linux or `base64 -i certificate.p12` on macOS.
`make-dmg.sh` imports the certificate into a temporary keychain and deletes that
keychain when it exits. For a local signed image, export the same six values
before you run it.

### Releases without a macOS runner

GitHub sometimes has no free macOS runner. It then cancels the queued `macos`
job after about 15 minutes, before any step runs, with the annotation "The job
was not acquired by Runner of type hosted even after multiple attempts". That
must not hold back the Linux packages, so the `release` job in `ci.yml` goes
ahead without the macOS image in exactly this case:

1. The release job runs when `test`, `select` and every `kde` leg succeeded,
   whatever the macOS result. Its "Check the macOS job" step accepts a
   successful `macos` job. Otherwise it reads the run attempt's jobs from the
   GitHub API, and
   [macos-release.js](../packaging/ci/macos-release.js) `deferral` passes only
   when every macOS job was cancelled with no runner and no steps. A macOS job
   that ran and failed, timed out or was skipped still fails the release.
2. semantic-release gets `BRANCH_TRUCE_MACOS_DEFERRED=true`, and
   [semantic-release.js](../packaging/ci/semantic-release.js) then requires the
   native packages without the image and its manifest.
3. The release job dispatches `macos-backfill.yml` with the new tag. The
   backfill builds the parent of the tagged `chore(release)` commit, which is
   the revision CI validated, signs and notarizes the image, checks it against
   its manifest and uploads it with the label from `.releaserc.json`. It leaves
   a release that already has its image alone.
4. If that run gets no macOS runner either, the hourly schedule retries the
   latest release. It waits 30 minutes after publication and stops after a
   backfill build of that tag fails on a runner. To retry then, or to backfill
   an older release, run the workflow by hand with the tag:

   ```sh
   gh workflow run macos-backfill.yml -f tag=v1.12.0
   ```

On macOS the app uses the Fusion style and Breeze icons. Craft has no
`org.kde.desktop` style. [breeze-icons.sh](../packaging/macos/breeze-icons.sh)
fetches the icons, and they are compiled into the binary. Linux builds are
unchanged. Run each script with `--help` for its arguments.

## Node tooling and commit messages

The repository scripts and their tests need Node 24 or later:

```sh
npm ci
npm run typecheck
npm test
npm run check:tracker-refs
```

Node tests sit next to the module or script they test as `*.test.ts`, under
`scripts/`, `packaging/` and `tools/`, and `npm test` runs all of them. The
type check covers those TypeScript files and, through JSDoc, the JavaScript in
`packaging/ci/`. Shell and Python tests of the packaging scripts and tools live
under `tests/packaging/` and `tests/tools/` and run in CTest.

Commit messages follow Conventional Commits. `npm ci` installs a commit-msg
hook that runs commitlint, and CI runs the same check. semantic-release
derives the release version from the messages.

Sift ticket IDs and links to individual tickets belong only inside Sift. Keep them
out of source, tests, documentation, knowledge nodes and commit messages, including
bodies and trailers. Describe the behavior directly. `check:tracker-refs` checks
tracked files, and commitlint checks the entire commit message.

## Preview

After a desktop build, `tools/preview-app.sh` takes a light and a dark
screenshot of the window on a real conflict. It runs on the current sway
session, such as the headless one agents use here:

```sh
PREVIEW_FILE=notes.md PREVIEW_SIZE=1440x900 tools/preview-app.sh
PREVIEW_FILE=tracked.txt PREVIEW_SIZE=1280x800 tools/preview-app.sh
PREVIEW_FILE=tracked.txt PREVIEW_SIZE=1280x720 tools/preview-app.sh
PREVIEW_FILE=notes.md tools/preview-app.sh /path/to/branch-truce
# Without PREVIEW_FILE, the default selection is the outside-app binary file.
```

For each of BreezeLight and BreezeDark, the script builds a repository stopped
on a merge with three conflicting files: `tracked.txt` (text), `notes.md`
(Markdown) and `image.bin` (binary, listed as outside the app). It starts the
app fullscreen with a private home and XDG directories and no D-Bus session.
Once the session's recovery journal appears it waits `PREVIEW_SETTLE` seconds
(default 1), saves the window with grim and stops the app. stdout gets one PNG
path per scheme. The PNGs go to `PREVIEW_OUTPUT`, or to a new
`/tmp/bt-preview-shots.*` directory that you remove when done. The script
writes nothing to the checkout or `$HOME` and stops only the app it started.

Captures repeat from run to run. Each run builds the fixture, its home and its
logs in a new `/tmp/bt-fixture.*` directory and deletes it on exit. The window
heading shows only the repository name, not that path, and the fixture's
commits carry fixed dates, so the footer shows the same commit ids. Two runs
on one build at `PREVIEW_SIZE=1280x800` with `PREVIEW_FILE=tracked.txt` gave
byte-identical decoded pixels in both schemes, so a before and after
comparison needs no masking. Concurrent runs do not share a fixture, but they
share the sway session, so run the script under `flock` when several sessions
share a host. A run killed with SIGKILL leaves its `/tmp/bt-fixture.*`
directory behind; remove it.

Without `PREVIEW_FILE` the app selects its first file, `image.bin`, so the
captures show the outside-app notice instead of the comparison. `PREVIEW_FILE`
names one of the three fixture files and passes it to the app's hidden
`--mergetool-path` option. With `tracked.txt` or `notes.md` the captures show
that file in the left source, editable result and right source panes. Any other
value stops the script before it launches the app, because the app would fall
back to its first file.

Each launch gets `PREVIEW_TIMEOUT` seconds (default 180) to show its window and
load its files. On an idle host that takes under 15 seconds, but the app renders
in software on the headless session and a host busy with builds can stretch it
past a minute. On timeout the script prints the end of the app's log.

`PREVIEW_SIZE=WIDTHxHEIGHT` captures at that logical screen size instead of the
size of the focused output. The script adds a temporary headless output with
`swaymsg create_output` and finds its name by comparing the output list before
and after, because sway numbers new outputs with a counter. It sets that
output's mode and scale 1, opens the app there and checks that the fullscreen
window has the requested size. On every exit, including a failure or an
interrupt, it unplugs the output and gives focus back to the output that had
it. It never changes another output's mode, so `HEADLESS-1`, which VNC shows,
keeps its size. The PNG names end in the size, such as
`branch-truce-BreezeLight-1280x800.png`.
Agents sharing the headless session run the script under
`flock /tmp/branch-truce-preview.lock`, so two runs never add outputs at once.

`PREVIEW_MERGETOOL=1` captures Git's waiting notice and checks its colour:

```sh
PREVIEW_MERGETOOL=1 PREVIEW_SIZE=1280x800 tools/preview-app.sh
PREVIEW_ACCENT=227,0,22 PREVIEW_MERGETOOL=1 PREVIEW_SIZE=1280x800 tools/preview-app.sh  # must fail
```

The script then runs `git mergetool --no-prompt --tool=truce -- FILE` in the
fixture, with `FILE` from `PREVIEW_FILE` (default `tracked.txt`) and the
`truce` tool in the fixture's private Git configuration. The launcher Git runs
starts the window, which the script finds by its arguments. After the journal
it waits for the launcher's intake in the private runtime directory, then
captures. The PNG names carry `-mergetool`. Kirigami paints an Information
notice with a 1 px border in the colour set's `ForegroundActive` and a fill of
20 % of that colour over `BackgroundNormal`. The script computes both from the
stock `/usr/share/color-schemes` file for the Window and View sets and counts
the framed bands of that fill in a PPM copy of the capture. It fails unless
there is exactly one. `PREVIEW_ACCENT=R,G,B` writes that `ForegroundActive`
into the app's private `kdeglobals`, as a user's accent colour does, while the
expected colours stay stock, so a red accent fails the check. Stopping the
window makes the launcher return a failure, and Git restores the file. Pass
`PREVIEW_SIZE` so the capture has scale 1.

`tools/lib/fixture.sh` builds the fixture. The installed-artifact validator,
the package checkers and the install-prefix check use the same functions for
their single `tracked.txt` conflict.

### README media

The README screenshots, GIF and video are local development captures from
2026-11-11. [Platform validation](platform-validation.md#current-development-captures)
describes them, and their [provenance](images/readme-media-provenance.json)
records the executable hash, commands and image hashes. To produce a new
comparison pair from a sway session, set `capture_dir` to a new owned artifact
directory and run:

```sh
PREVIEW_FILE=notes.md PREVIEW_SIZE=1440x900 PREVIEW_OUTPUT="$capture_dir" \
    flock /tmp/branch-truce-preview.lock tools/preview-app.sh \
    build/desktop/src/app/branch-truce
```

Retain the printed `branch-truce-BreezeLight-1440x900.png` and
`branch-truce-BreezeDark-1440x900.png`, the source revision, build identity,
command, date and display environment. Inspect the actual captures before you
update the documentation images, provenance and README caption.

Screenshots alone do not establish eight visible rows, control or menu
reachability, or no-wrap fit. The window-fit journey checks those
([ui-design.md](ui-design.md#vertical-budget)). Development-build captures on
sway do not replace installed-package or real Plasma evidence.

## Install

A desktop build installs eight files under `CMAKE_INSTALL_PREFIX`, placed by
ECM's KDE install directories:

- `bin/branch-truce`, the GUI. With `--mergetool` it is the blocking launcher.
- `share/applications/com.canpicasoft.branch-truce.desktop`
- `share/metainfo/com.canpicasoft.branch-truce.metainfo.xml`
- `share/icons/hicolor/scalable/apps/com.canpicasoft.branch-truce.svg`
- `share/icons/hicolor/<size>/apps/com.canpicasoft.branch-truce.png` for
  `16x16`, `22x22`, `24x24` and `32x32`

The icons are copied from the branding pack in
`assets/branding/platform/linux/hicolor/`: the scalable file is the detailed
symbol, and the PNGs are the simpler drawing made for 16 to 32 px. Regenerate
the pack with `assets/branding/source/rebuild.py`; do not edit the icons by hand.

The QML module is compiled to QML bytecode inside the executable, not to C++
([target-platforms.md](target-platforms.md#qml-bytecode-instead-of-compiled-c)
explains why), so no QML directory is installed and the installed program
reads nothing from the source or build tree. Qt, Kirigami and the KDE style
come from system packages. The
application ID is `com.canpicasoft.branch-truce`, using the reverse-DNS form of
the organization domain `canpicasoft.com`. The GUI sets it as its desktop file
name, which is how Plasma matches a window to the entry and icon. For a prefix
outside the system data directories, add `<prefix>/share` to `XDG_DATA_DIRS` so
menus and icon lookup find the files. The per-OS `.deb` packages, their build containers and
their inspection are described in [target-platforms.md](target-platforms.md).

```sh
cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
    -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build "$build" --parallel 2
cmake --install "$build"
```

To check an install without touching the system or your home, run:

```sh
./tools/verify-install-prefix.sh --mergetool-tests build/desktop/tests/branch_truce_mergetool_tests
```

The script copies the package build inputs of
`packaging/scripts/stage-source.sh` (tracked and untracked non-ignored files)
and `package.json` into a fixture under `${TMPDIR:-/tmp}`, builds and installs
a Release prefix, and deletes the copied sources and build tree before
launching anything. It then:

1. Compares the deployed file list with the eight files above and runs
   `desktop-file-validate` and `appstreamcli validate --no-net`.
2. Runs the installed `branch-truce --version` and
   `branch-truce --smoke-test <repo>` on a disposable merge conflict.
3. Starts the desktop entry with `gio launch`, attaches the installed
   `branch-truce --mergetool` to that GUI, and checks that the launcher blocks
   and leaves the file unmerged until the GUI closes.
4. Runs `git mergetool` with the installed launcher, which starts the installed
   GUI itself, and checks the same blocking and release.
5. With `--mergetool-tests`, runs the mergetool protocol suite against the
   installed executable. This covers the resolved handoff, where the launcher
   exits 0 and Git stages the file.

Launches run with `env -i`, an isolated `HOME` and XDG directories inside the
fixture, and offscreen software rendering. The script prints every install and
launch command, and removes the fixture and any process it started on exit.
The session socket sits in the fixture's `XDG_RUNTIME_DIR`, under
`branch-truce/`. A runtime path too long for a Unix socket would move it to
`/tmp/branch-truce-<uid>`, outside the fixture, so the script refuses such a
fixture path.

The metainfo identifies Branch Truce contributors as the developer, links to
the project homepage, and declares GPL-3.0-or-later as the project license.
The validators run without suppressing missing-homepage warnings.

On 2026-10-25, when the install had four files, every step above passed on
the development host: `RUNPATH` `$ORIGIN:$ORIGIN/../lib/x86_64-linux-gnu`, both validators
passed, the smoke test opened the merge session, the desktop-launched and the
launcher-started GUIs each held their launcher until they closed (exit 1,
file unmerged), and the protocol suite passed 7/7 against the installed
executable. A Plasma menu launch, Wayland and a physical display were not
exercised.

## Platform evidence

The development host runs Tuxedo OS 24.04.4 with GCC 13.3.0, CMake 4.2.3,
Git 2.43.0, Qt 6.10.2 and ECM/Kirigami 6.24.0. The release pipeline builds
Kubuntu DEB, Fedora 44 RPM and pinned Arch pkg.tar.zst artifacts
([target-platforms.md](target-platforms.md)). The user reports that the
Kubuntu release DEB works on Tuxedo OS. Real desktop Wayland, theme, scaling
and accessibility coverage is limited to the dated
[platform validation record](platform-validation.md).
