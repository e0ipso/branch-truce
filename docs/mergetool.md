# Use Branch Truce as Git's merge tool

`git mergetool` can hand each conflicted path to Branch Truce and wait until
you either mark it resolved or leave it. This page gives the configuration
that the real-parent tests pass with, and explains who writes and who stages
the file at each step. The transport and the full list of tested behaviours
are in [mergetool-launcher.md](mergetool-launcher.md).

What has been run:

- The `git.mergetool-parent` test suite runs `/usr/bin/git mergetool`
  against the launcher built from this repository. Only Git 2.43.0 on a
  Tuxedo OS 24.04 host has been tested.
- The installed package's `/usr/bin/branch-truce` ran under a real
  `git mergetool` in containers of both OS bases: Git 2.53.0 on the
  Kubuntu 26.04 base, one handoff resolved and one with the window killed,
  and Git 2.43.0 on the Tuxedo OS 24.04 base. See
  [platform-validation.md](platform-validation.md#mergetool-handoff-with-real-git).

Neither is a claim that the tool works on a Kubuntu 26.04 or Tuxedo OS
desktop. No real desktop has run it, so the Plasma menu, KWin scaling, input
methods and screen readers are untested. See the status table in
[platform-validation.md](platform-validation.md#historical-installed-package-status).

## Register the tool

Run these once. They write to your global Git configuration (normally
`~/.gitconfig`):

```sh
git config --global mergetool.truce.cmd \
    "MERGED=\"\$MERGED\" BASE=\"\$BASE\" LOCAL=\"\$LOCAL\" REMOTE=\"\$REMOTE\" '/usr/bin/branch-truce' --mergetool"
git config --global mergetool.truce.trustExitCode true
git config --global mergetool.keepBackup false
git config --global mergetool.keepTemporaries false
```

The tests write the same tool section.
[mergetool-launcher.md](mergetool-launcher.md#tested-with-a-real-parent) lists
their complete configuration.

`/usr/bin/branch-truce` is where the `.deb` installs the program. For a
build tree or a custom install prefix, put that absolute path between the
single quotes instead, for example
`'/home/you/src/branch-truce/build/desktop/src/app/branch-truce'`. Git
splits the command into words and expands filename patterns before it runs
it, so a run of spaces in the path becomes one space and `*`, `?` or `[` can
expand. Use a path without either.

Some details matter:

- Git sets `MERGED`, `BASE`, `LOCAL` and `REMOTE` in its own shell but does
  not export them. The `NAME="$NAME"` assignments are how the launcher gets
  them. Do not drop them.
- `trustExitCode = true` makes Git stage the path only when the launcher
  exits 0, and restore its backup otherwise. Configurations without it have
  not been tested.
- The tests also ran with `core.autocrlf = false` and with
  `mergetool.writeToTemp` unset. Other checkout conversion settings have
  not been run under a real parent.

You can also set `merge.tool` to `truce` so that a plain `git mergetool`
picks it. The tests always pass `--tool=truce` instead.

## Use it on macOS

Install the app from the `.dmg` ([README](../README.md#macos)). The executable
is inside the bundle, and its name has a space. Use the same `git config` lines
as on Linux, with that path between the single quotes:

```sh
git config --global mergetool.truce.cmd \
    "MERGED=\"\$MERGED\" BASE=\"\$BASE\" LOCAL=\"\$LOCAL\" REMOTE=\"\$REMOTE\" '/Applications/Branch Truce.app/Contents/MacOS/Branch Truce' --mergetool"
git config --global mergetool.truce.trustExitCode true
git config --global mergetool.keepBackup false
git config --global mergetool.keepTemporaries false
```

One space in the path is safe. Git turns a run of two or more spaces into one,
so keep the path free of such runs.

- Use Apple's Git, `/usr/bin/git`. It runs the Command Line Tools or Xcode Git.
  The trust rule accepts a root-owned directory that only the `admin` group may
  also write, such as `/Applications` for Xcode (see
  [Process and trust policy](../TECH_SPEC.md#process-and-trust-policy)).
- Homebrew Git under `/opt/homebrew` is normally owned by you and writable by
  the `admin` group. Branch Truce probably refuses it. This is not verified on
  a real Mac. If you see `Git needs a trusted executable outside an absolute
  directory, not ... in ...`, use Apple's Git.
- When `mergetool.writeToTemp` is `true`, Git writes its files to `$TMPDIR`,
  and the launcher reads them there. On macOS it follows only root-owned
  system links such as `/var` and `/tmp`.
- Publishing a result accepts the system attribute `com.apple.provenance` and
  refuses every other extended attribute. See
  [destination-publication.md](destination-publication.md).

CI runs these steps on macOS, and the user reports that the `.dmg` works on an Apple silicon Mac. See [platform-validation.md](platform-validation.md#macos-arm64).

## Run it

Start from a merge or rebase that stopped with conflicts:

```sh
git mergetool --tool=truce            # every unmerged path, in name order
git mergetool --tool=truce -- path    # one path
```

Git runs the launcher once per path and waits for it. If no Branch Truce
window has this repository open, the launcher starts one, which opens on the
path Git launched. If a window already has it open, for example one started
with `branch-truce /path/to/repository`, the launcher attaches to that
window. The window shows "Git is waiting on this path." on the waiting file.
If another file is selected when Git attaches, the window names the path
instead: "Git is waiting on <path>. Mark resolved hands it back, or leave it
unresolved." The window hides that message while the waiting file shows its
own waiting notice, so there is one waiting notice.

A window the launcher starts writes nothing into the `git mergetool`
terminal. The launcher waits 15 seconds for it to open; add
`--session-wait <seconds>` after `--mergetool` in the tool command to wait
longer on a slow machine. Add `--no-window` after `--mergetool` to stop the
launcher starting a window. It then
exits 1 with "No Branch Truce session is listening for this repository."
when none is open, and Git restores the file.

The launcher and the window talk over a socket in
`$XDG_RUNTIME_DIR/branch-truce`, or `/tmp/branch-truce-<uid>` when that path
is too long. Both must run as the same user.

Start `git mergetool` from the same environment as the window, or let the
launcher start the window. A window whose Git reads other configuration files
(`HOME`, `XDG_CONFIG_HOME` or `GIT_CONFIG_*` differ) refuses the launch, since
Git stages the result with its own configuration.

## Save and Mark resolved

Save keeps a draft inside Branch Truce. It does not write the repository
file and does not touch the index. While Git waits, the file still holds the
bytes it had when Git launched the tool, and `git ls-files --stage` does not
change. A saved draft does not count as reviewed or resolved.

Mark resolved declares that you reviewed the result on screen. If some
source choices are still undecided, the app first asks you to confirm the
result with Confirm resolution, or Cancel, which leaves text and choices as
they were. Then it saves that exact revision, writes it to the file Git
launched and tells the launcher. The launcher exits 0, and Git runs its own
`git add` on the path. If something else changed the file after Git launched
the tool, Mark resolved refuses to overwrite it.

The app never stages a path that Git launched. It shows "Written,
unresolved. Waiting for Git to stage <path>." and counts the file resolved
only once the index holds the reviewed bytes. Check Git staging repeats that
test. If Git stages different bytes, for example because something rewrote
the file after the launcher exited, the file shows "Written, unresolved. The
index does not contain the reviewed result." and stays outstanding.

Once Git has staged the reviewed result and launches the next path, the
window selects that path. A large file is selected too, before it is loaded,
and its notice asks you to load it. If you selected another file after Mark
resolved, that file stays selected.

Mark resolved on a path Git has not launched yet waits for Git to reach it
("Waiting for Git to launch this path. It is not resolved."). A path Git
launched while the window still waits for Git to stage an earlier path shows
no waiting text, and Mark resolved on it says "Git launched this path. Try
again once Git has staged the earlier path. It is not resolved." When no
launcher is waiting and the index holds every result handed to Git, Parent
Git is finished hands the remaining files back to the app. From then on the
app stages a file itself when you mark it resolved.

Neither action continues the merge or rebase or creates a commit. Run
`git merge --continue`, `git rebase --continue` or `git commit` yourself
afterwards.

## Leave, cancel and close

Every way out except Mark resolved makes the launcher exit non-zero. Git then
stages nothing for that path, and your drafts stay in Branch Truce:

- Leave unresolved, on the waiting file, sends Git an explicit leave. Git
  prints "merge of <path> failed". The file gets its launch bytes back, even
  if something else edited it during the wait. When more paths remain, Git
  asks whether to continue with them.
- Closing the window while work is outstanding opens a summary. Leave with
  work outstanding keeps every draft, sends a leave to every waiting launcher
  and runs no Git command. It stays disabled while a resolution is running
  or unsaved input has not reached the recovery store yet. Finish appears
  instead when nothing is outstanding. No real-parent test covers this
  dialog.
- If the window is killed, the launcher prints "The launcher
  closed before an explicit decision." and the file gets its launch bytes
  back.
- Ctrl+C in the terminal stops Git without staging. The file keeps its launch
  bytes, but Git 2.43 has no interrupt handler, so its `BACKUP`, `LOCAL`,
  `REMOTE` and `BASE` copies stay in the worktree for you to delete.

Opening the repository again in Branch Truce restores the saved drafts,
including drafts for paths Git never launched.

## What Branch Truce does not control

Git runs the configured command in its own shell. Everything Git does before
the launcher starts is outside the app: writing the file and its copies, and
running checkout filters, hooks or a filesystem monitor. So is Git's own
`git add` after the launcher exits. The app checks the result in the index, but it cannot stop
Git or another program changing the file before that. When `core.fsmonitor` is
set during the wait, Mark resolved still writes the file but refuses to release
Git, and leaving restores the launch bytes. See
[mergetool-launcher.md](mergetool-launcher.md#trust-boundaries).
