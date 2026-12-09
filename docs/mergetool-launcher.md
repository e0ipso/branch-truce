# Mergetool launcher

This is the transport for Git's mergetool parent. Compatibility is declared
only for the configuration and behaviour listed under "Tested with a real
parent" below. It is not a Kubuntu 26.04 claim. For setup and day-to-day use,
see [mergetool.md](mergetool.md).

Installed Git 2.43 runs the tool once per path. Its shell sets `BASE`,
`LOCAL`, `REMOTE` and `MERGED` for the evaluated `mergetool.<tool>.cmd` and
does not export them. The command assigns those four names into the launcher
environment, then runs `branch-truce --mergetool`. With `trustExitCode`
enabled, exit 0 is followed by `git add -- "$MERGED"`. Any other exit moves
Git's backup back onto `MERGED` and deletes the temporary inputs.

## Transport

`branch-truce --mergetool` is a headless process. The open GUI session listens
on a same-user local socket. The session key is the SHA-256 of the canonical
worktree root, the operation (`merge` or `rebase`) and the two stage commit
ids. The socket is `bt-mt-` plus the first 32 hex characters of that key.
The window that listens holds `<socket>.lock` for as long as it listens. A
second GUI that finds the lock held does not touch the socket; it says that
another window receives the launches. A lock and socket left by a window that
crashed are taken over.

The socket does not depend on `TMPDIR`. The GUI and the launcher use the same
lookup, `mergetoolSocketDirectory()` of their `XDG_RUNTIME_DIR`; main passes
the GUI's result to the session:

1. `$XDG_RUNTIME_DIR/branch-truce`, when `XDG_RUNTIME_DIR` is absolute and the
   whole socket path stays within 106 bytes. A Unix socket address holds 107,
   and Qt reserves one more byte on Linux.
2. Otherwise `/tmp/branch-truce-<uid>`.

The GUI creates that directory with mode 0700 and refuses one that is not a
real directory, is owned by another user or grants group or other access. The
Linux abstract socket namespace is not used, because it has no filesystem
permissions. Both ends check the other with `SO_PEERCRED`: the launcher before
it sends its attach frame, and the session before it reads a connection. The
session closes a connection that has not sent a complete attach frame within
5 seconds, and any connection beyond 32 open at once.

When the session cannot listen, the startup state is `ReadyWithoutMergetool`
instead of `Ready`, and the detail starts with "Mergetool attach is
unavailable:" and the reason. The files stay open in the app. A launcher for
that worktree exits 1 and Git restores `MERGED`. It reports the unusable
directory when it cannot keep its inputs there, and otherwise "No Branch Truce
session is listening for this repository."

The launcher discovers that same identity, copies the temporary inputs and the
initial `MERGED` bytes into `<socket directory>/intake/<session>/<invocation>/`,
each directory with mode 0700, then sends one attach frame. The session checks
those bytes against the manifest off the GUI thread before accepting the
waiter. The launcher removes its copies when it exits, and a session that
starts listening removes those of launchers that were killed. That prune keeps
an intake whose owner record is not completely written yet, until the intake is
a minute old, so a window that starts listening while a launcher writes its
intake does not delete it. Each path has at most one live waiter. A repeated
attach for that path is rejected and does not release the first waiter. Another
path can wait, but it is not assigned until the previous path's offer has been
acknowledged.

The window holds back a file of more than 4000 lines until the user loads it.
An attach for such a file is accepted as an unassigned waiter. While another
file is selected, the window shows "Git is waiting on <path>. Load the large
file to resolve it, or leave it unresolved."; the large file itself shows only
its own waiting notice. After the user loads the large file, the session assigns the
waiter. If the load leaves the file unsupported, the waiter stays unassigned.
While the waiter is unassigned, Mark resolved stays blocked for the path, and
the file's notice offers Leave unresolved, which releases only that launcher.

The session refuses an attach for a path it cannot wait on, and the rejection
names the reason and the next step:

- Not a conflict in the session: "<path> is not a conflict in the open Branch
  Truce session. Reload the session or open the repository that git mergetool
  runs in."
- Support `OutsideApp`: "Branch Truce cannot edit <path>. Resolve it with
  another tool."
- Support `Unreadable`: "Branch Truce could not read <path>. Select it in this
  window to see why."
- A waiter already exists for the path: "Git is already waiting on <path>.
  Finish or leave that git mergetool run first."

The launcher prints every refusal in the terminal and exits 1. The window shows
the same text as a notice. The session's other refusals, such as a
configuration that differs or inputs that fail the manifest check, keep their
texts and are shown the same way, and so is an attach whose check runs out of
time. A frame that the transport refuses before the session reads it, such as
an invalid attach message, appears only in the terminal.

Frames are a 4-byte big-endian length plus one compact JSON object, at most
65536 bytes. `src/mergetool/MergetoolMessages.h` defines every message and
checks every field. Each frame names protocol version 3. The launcher sends
`attach` with its invocation, its intake and the configuration its Git reads
(`HOME`, `XDG_CONFIG_HOME`, `GIT_CONFIG_GLOBAL`, `_SYSTEM` and `_NOSYSTEM`,
and the command-line configuration in `GIT_CONFIG_PARAMETERS` and
`GIT_CONFIG_COUNT`, which `git -c ... mergetool` passes to its tools).
The session refuses an attach whose configuration differs from its own,
because the parent stages with that configuration and the release preflight
must inspect the same one. The session replies `attached` or `rejected`, and
later sends `resolved` or `leave`. `resolved` carries the published revision
and canonical object id. Either side answers a frame of another version or an
unknown kind with `unsupported` and its own version; the launcher then exits 1
and asks to restart Branch Truce so both come from one installation. The
session queues its frames and never waits for a write on the GUI thread. Once
a `resolved` frame is queued its delivery is unknown, so the session holds the
offer until the index shows whether Git staged it.

## Lifecycle

The launcher blocks until that reply. It returns 0 only for `resolved`, and
only while `MERGED` still holds the object that reply names: it asks Git to
clean-convert the current `MERGED` bytes, as `git add` will, and compares the
object id. Any other bytes restore the launch snapshot and return 1. Save
never writes `MERGED` or the index. Before the tool runs, installed Git moves
`MERGED` aside and copies those bytes back. Mark resolved writes that copy when
the bytes are still the launch snapshot, refuses a different file, and leaves
the path unresolved; the `resolved` reply lets the parent stage it. The GUI
then polls `verifyParentAcknowledgment`, 200 ms after the reply and backing
off to every 5 seconds for as long as the offer is held, and claims resolution
only when the index holds that exact object. A still-unmerged index stays
written and unresolved.

Leave, a rejected second attach, and a dropped launcher return non-zero. Only
the waiter that was accepted restores `MERGED` when its bytes differ from the
captured snapshot. Drafts and Save checkpoints stay in Branch Truce. A hard
quit, which destroys the session, drops open waiters without success. Closing
the window while work is outstanding opens a handoff dialog instead.
Its deliberate leave, `leaveSession`, keeps drafts in the recovery store, sends
an explicit leave to every waiting launcher and runs no Git command. While
the parent session is active, Mark resolved on a path Git has not launched
waits instead of staging it. `endParentSession` returns remaining files to app-owned staging only when
no waiter is blocked and no parent offer is still unverified.

If nothing is listening, the launcher can start the GUI on the discovered
worktree and wait for the socket. It passes the launched path, hex-encoded as
in the attach frame, with the hidden `--mergetool-path` option, so the window
opens on that file. The started GUI's standard input, output and error go to
`/dev/null`, so it writes nothing into the `git mergetool` terminal. It waits
15 seconds for that window to listen; `--session-wait <seconds>` after
`--mergetool` changes the wait, accepting finite values from 0 through 3600.
`--no-window` after `--mergetool` disables
that start. The session has 15 seconds to answer the attach; no answer, an
invalid frame or an answer for another invocation returns 1.

On leave the launcher writes the captured bytes to a temporary file next to
`MERGED` with the same permission bits, then renames it over `MERGED`, so a
crash leaves either version whole. Git's own restore after a failed tool moves
its backup over `MERGED` in the same way.

## Tested with a real parent

`git.mergetool-parent` (`tests/git/MergetoolParentTests.cpp`, fixture
`tests/fixtures/mergetool/RealParent.h`) runs `/usr/bin/git mergetool
--no-prompt --tool=<tool>` against the `branch-truce` launcher and a session
in the test process. Only Git 2.43.0 (Ubuntu package 1:2.43.0-1ubuntu7.4)
on TUXEDO OS 24.04 was exercised, on 2026-10-25. No other Git version was run.

Each case creates a throwaway repository with a real `git merge` conflict.
`HOME`, the XDG directories and `GIT_CONFIG_GLOBAL` point into temporary
directories, `GIT_CONFIG_NOSYSTEM=1`, `PATH=/usr/bin:/bin` and `LC_ALL=C`.
The user's Git configuration and repositories are never read. This is the
exact tested global configuration, with the launcher path single-quoted:

```ini
[mergetool "truce"]
	cmd = MERGED=\"$MERGED\" BASE=\"$BASE\" LOCAL=\"$LOCAL\" REMOTE=\"$REMOTE\" '/path/to/branch-truce' --mergetool
	trustExitCode = true
[mergetool]
	keepBackup = false
	keepTemporaries = false
[core]
	autocrlf = false
[init]
	defaultBranch = main
[user]
	name = Branch Truce Tests
	email = tests@example.invalid
```

`mergetool.writeToTemp` is unset, so Git writes its temporaries next to
`MERGED`. Two test-only tools run the same command and then do more in the
parent's shell. `truce-gated` records the launcher's exit status and holds
the parent before Git stages or restores. `truce-tamper` overwrites `MERGED`
after a successful launcher exit. Neither is a recommended setup.

These behaviours pass and are the compatibility declaration:

- Save writes a checkpoint in the app store only. While Git stays inside
  the tool command, `MERGED` keeps its launch bytes and `git ls-files
  --stage` does not change.
- After Mark resolved the launcher exits 0, and Git's own `git add` stages
  the path. With the parent held before that `git add`, the session does not
  report the path resolved. It reports it once the index holds the offer's
  canonical object id, which equals `git hash-object` of the reviewed text.
- If the parent stages other bytes, the session reports "Written,
  unresolved. The index does not contain the reviewed result."
- Leave (`leaveMergetool` on the waiting path), a hard quit that destroys
  the session, and a terminal interrupt (SIGINT to Git's process group) all
  fail the tool without staging. After leave or a hard quit,
  `MERGED` holds the launch bytes again, even after an outside edit during the
  wait. After an interrupt `MERGED` keeps the launch bytes, and Git 2.43 leaves
  its BACKUP, LOCAL, REMOTE and BASE files in the worktree because it has no
  interrupt trap. The saved draft stays in the session, and a new session on
  the same repository restores it.
- `leaveSession` sends the waiting launcher an explicit leave. The launcher
  exits 1 without reporting a missing decision, Git prints "merge of <path>
  failed" and stages nothing. `MERGED` holds the launch bytes again, even
  after an outside edit during the wait. With one launched path `git
  mergetool` exits 1 and `git ls-files --stage` does not change. With no
  paths given and three unmerged paths, the first resolved and staged before
  the leave, the second gets the leave. Git then asks whether to continue,
  and after "n" it exits 1 with the index as it was before the leave and the
  third path never launched. A new session on the same repository restores
  every saved draft, including one for a path Git never launched. The
  window-close handoff dialog is not covered by a real parent.
- Choosing a blocked recovery session in the window while Git waits keeps
  the launcher attached. The chosen store captured the launched path before
  Git's backup copy gave `MERGED` a new inode. The launcher's `MERGED` copy
  holds the captured launch bytes, so the restored draft stays editable, and
  Mark resolved makes the launcher exit 0 and Git stages the reviewed object.
- An outside edit of the launched path before that choice leaves the restored
  draft with a recovery error, and Mark resolved refuses it. Git stays blocked
  and nothing is staged. Leave then makes the launcher exit 1, `MERGED` holds
  the launch bytes and `git ls-files --stage` does not change.
- Staging the launched path or setting `core.autocrlf` before that choice also
  keeps the recovery error, although `MERGED` still holds the launch bytes.
  Editing and Mark resolved are refused, Git stays blocked, and Leave makes the
  launcher exit 1 with `MERGED` holding the launch bytes.
- Each invocation gets its own intake. Its copies match Git's LOCAL, REMOTE
  and BASE files while the tool runs, and are gone once its launcher exits.
- Running `git mergetool` with no paths visits unmerged paths in name order.
  Mark resolved on the second path waits. That path is not offered while Git
  is held before staging the first, and it stays blocked and unacknowledged
  after the first is staged, even when both resolve to the same object.

## Trust boundaries

Git evaluates the configured `cmd` as `( eval $merge_tool_cmd )`. The value
is unquoted, so the shell splits it into words and expands filename patterns
before `eval`. A literal newline or a run of spaces inside quotes becomes one
space. Keep the launcher path free of whitespace runs and glob characters.

The parent shell and everything it runs before the launcher are outside the
app's control. Git has already written `MERGED`, its backup and its
temporaries, and has run any checkout conversion or filesystem monitor
configured at that point. The launcher trusts the four paths it receives and
copies their bytes. The app's guards protect only the staging handoff that
follows. The real-parent fixture covers one guard. When `core.fsmonitor` is set
during the wait, Mark resolved still writes `MERGED`, then refuses to release
the parent ("unsupported partial repository or filesystem monitor setting").
The monitor never runs, and leave restores the launch bytes. Guards for
filters, hooks and other helpers are covered by `git.adapter`, not by a real
parent.
