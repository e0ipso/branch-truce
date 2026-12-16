<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/branding/svg/for-dark/branch-truce-horizontal.svg">
    <img src="assets/branding/svg/for-light/branch-truce-horizontal.svg" alt="Branch Truce" width="360">
  </picture>
</h1>

A standalone text conflict resolver for Git on Linux and KDE, and on macOS with Apple silicon. Review captured sources beside an editable result, track each file in the sidebar and return to your merge or rebase. Works offline, with no account.

**[Download](https://github.com/e0ipso/branch-truce/releases/latest)** · **[Get started](#use-it)** · **[Set up git mergetool](docs/mergetool.md#register-the-tool)**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/comparison-dark.png">
  <img src="docs/images/comparison-light.png" alt="Current Branch Truce comparing C++ retry policies, with an editable result, one unresolved conflict, one accepted line and one ignored line" width="1200">
</picture>

*Breeze Light and Dark captures from 2026-11-11, produced locally from source `18d528e73502`. [Media provenance](docs/images/readme-media-provenance.json) records the source and original files. These development captures use headless Wayland; [installed-desktop validation](docs/platform-validation.md#redesign-evidence-still-required) has a separate scope.*

## Explore the current app

<img src="docs/images/demo.gif" alt="Animated gallery of the current comparison, ordered-choice preview, common earlier version and binary-file guidance" width="1200">

*An animated sequence of actual application captures, showing comparison, preview, earlier context and binary-file guidance. This is a gallery of application states, not a continuous interaction recording. [Watch the video version](docs/images/demo.mp4).*

## Work through the conflict

<table>
  <tr>
    <th>Review the exact change</th>
    <th>Get the earlier context</th>
  </tr>
  <tr>
    <td><a href="docs/images/choice-preview.png"><img src="docs/images/choice-preview.png" alt="Current text beside the proposed Right then Left combination, with keyboard selection in the read-only preview" width="580"></a></td>
    <td><a href="docs/images/earlier-version.png"><img src="docs/images/earlier-version.png" alt="The common earlier version below the comparison panes, with selectable read-only text" width="580"></a></td>
  </tr>
  <tr>
    <td>Resolve each conflict from the result: use the left side, the right side, both in either order, or edit it yourself. Preview broader changes before applying them.</td>
    <td>See what both branches started from. Syntax highlighting, word-level differences and connected passages help you follow the changes.</td>
  </tr>
</table>

*Reading-view screenshots from the same 2026-11-11 local run, using the Fusion controls style. [Provenance](docs/images/readme-media-provenance.json) records their original files and hashes.*

Step through remaining conflicts, find a passage, wrap long lines or reveal spaces and tabs. Choices and typing share an undo history.

Your work survives closing the window or a crash. Branch Truce restores edits and choices when you reopen the same merge or rebase. Files it cannot edit stay in the file list with a reason, so you can handle them in another tool.

## Install

Release targets are Kubuntu 26.04, Fedora 44 and Arch Linux, all on x86_64. Download the matching asset from the [latest release](https://github.com/e0ipso/branch-truce/releases/latest) when available.

| System | Package |
| --- | --- |
| Kubuntu 26.04 | `branch-truce_<version>_amd64-ubuntu26.04.deb` |
| Fedora 44 | `branch-truce-<native-version>-1.fc44.x86_64.rpm` |
| Arch Linux | `branch-truce-<native-version>-1-x86_64.pkg.tar.zst` |

Install the downloaded package with your system's package manager:

```sh
# Kubuntu
sudo apt install ./branch-truce_*_amd64-ubuntu26.04.deb
# Fedora
sudo dnf install ./branch-truce-*.fc44.x86_64.rpm
# Arch Linux
sudo pacman -U ./branch-truce-*-x86_64.pkg.tar.zst
```

Dated offscreen container results cover native package installation, smoke launch, upgrade and removal; those results apply to the recorded revisions. The user reports that the Kubuntu DEB also installs and works on Tuxedo OS; there is no separate Tuxedo release build. Container checks and that report do not establish compatibility across real desktop versions. See [target platforms](docs/target-platforms.md), the dated [desktop validation record](docs/platform-validation.md), or [build from source](docs/build.md).

### macOS

Download `branch-truce-<version>-arm64.dmg` from the [latest release](https://github.com/e0ipso/branch-truce/releases/latest). It needs macOS 13.3 or later on Apple silicon. Open the image and drag Branch Truce to `/Applications`. When GitHub has no macOS build machine free, a new release comes out without the image and gets it later, usually within a few hours.

Release images are signed with a Developer ID, notarized by Apple and stapled, so macOS opens the app after its usual confirmation for downloaded apps. Images from releases before signing started are unsigned: to open one of those, right-click `Branch Truce.app` and choose Open (macOS 13 and 14), or choose Open Anyway in System Settings → Privacy & Security (macOS 15 and later).

CI builds and tests the macOS app. The user reports that the `.dmg` works on an Apple silicon Mac (2026-12-08); see [target platforms](docs/target-platforms.md#macos-arm64). To use it with Git, follow [Use Branch Truce on macOS](docs/mergetool.md#use-it-on-macos).

## Use it

When Git stops a merge or rebase on conflicts, open the repository:

```sh
branch-truce                     # current repository
branch-truce /path/to/repository
```

The sidebar lists each file with its status, including work that needs another tool. A resolved row uses a positive status icon and text only after the result is verified in Git. The session toolbar steps through remaining conflicts; its conflict count is separate from the undecided source-decision count in the file row's tooltip. Save, Mark resolved, editing and reading controls are in the file toolbar, with a menu for overflow actions.

The left and right sources surround the editable result. Source headings distinguish their captured role from their commit identity, including during a rebase. Hover a source range to follow its connection to the result. Each conflict offers Use left, Use right, Both and Edit on its first Result row. A source range's context menu offers Accept and Ignore for each of its lines, then its conflict's actions. The result gutter shows a line number and one state glyph; inspect the glyph for provenance and decisions.

1. Pick a file and compare the changes. Opening a session leaves your files and Git index untouched. Show the common earlier version when you need context.
2. Compose your result with source choices or direct edits. **Save** keeps a draft inside Branch Truce. **Mark resolved** writes the reviewed result and verifies that path's staging in Git. With `git mergetool`, it hands the result back to the waiting Git process and waits for staging confirmation.
3. Review the session handoff and return to your terminal to continue the merge or rebase. Branch Truce leaves continuing and committing to you.

The panes use the desktop's focus treatment and scroll bars. Short windows can scroll the work area; use the sidebar toggle and toolbar overflow to reach controls.

Prefer `git mergetool`? [Register Branch Truce](docs/mergetool.md#register-the-tool), then run:

```sh
git mergetool --tool=truce
```

## Contributing

See [build and test instructions](docs/build.md) to get started. The [knowledge base](.ai/kenkeep/ENTRY.md) records project conventions; [PRD.md](PRD.md) and [TECH_SPEC.md](TECH_SPEC.md) describe scope and architecture.

## License

[GPL-3.0-or-later](LICENSE).
