# Recovery journal version 3

The `RecoveryJournal` that each `SessionStore` owns keeps automatic recovery under
`<GenericDataLocation>/Branch Truce/recovery/v1/<session-uuid>/`, normally
`~/.local/share/Branch Truce/recovery/v1/<session-uuid>/`. The root does not
depend on the organization or application name. Each model
starts with a new store. Startup adopts a validated inactive store for the same
operation when exactly one matches, or when exactly one of several matches holds
app edits. Tests and adapters can supply an absolute store directory.
The store is independent of the repository, Git index and mergetool files.

## Layout and integrity

The session directory and `payloads/` have owner-only directory permissions.
Journal and payload files have owner read/write permissions. Symlink entries,
nonregular files, foreign owners and publicly accessible payloads are refused.
Only the holder of the store's lease can append: `storage::RecoveryLease` owns
`session.lock` in the store and is the only type with a commit method. A window
takes its store's lease on first use, a restore takes the lease of every store
it inspects, and a running mutation keeps the lease its intent was committed
under until it has recorded its observation there.

`payloads/<sha256-hex>` contains exact immutable bytes. This includes result
text, raw source blobs, converted source bytes and normalized text, launch
bytes, and byte-valued identities and paths. Empty payloads have a real digest;
absent sources are JSON null. Payloads are written through `QSaveFile` without
direct-write fallback, flushed and synchronized before atomic publication.
Existing payloads must still match their digest; a store does not read again a
payload it wrote or verified. Before a record is appended, every directory the
store added an entry to since the last append is synchronized: the inventory
after a new store, the store after its journal, and `payloads/` after new
payloads. A durable record therefore never refers to an entry a power loss can
drop.

`journal` starts with `Branch Truce recovery journal v3` and a newline. Every
following newline-terminated JSON frame has `record` containing canonical
base64 and `sha256` containing the decoded record's SHA-256 hex digest. The
decoded JSON record has version 3, a decimal-string sequence starting at 1,
the preceding record digest, the `transaction` ID, a payload digest array, and
`state`, plus the decoded retained-byte charge. Storage validates the frame,
payload references and resource admission; recovery validates the domain state. A transaction ID appears once per
journal; a header or record with a later version is reported as written by a
newer Branch Truce rather than as damage.

State schema 3 belongs to recovery/. It names the action (`open`,
`replace-draft`, `undo`, `redo`, `manual-save`, `discard-to-checkpoint`,
`discard-to-staged`, `mark-resolved-review`, `write-outcome`, `stage-outcome`,
`support`, `load-large`, `mutation-intent`, `mutation-observation`), the file
identity and exact path references, the support status and detail, and the
complete current revision. Every enum is stored by name from one table per enum
in recovery/, and a name this build does not know is refused.

The current revision records its ID, the ID of the revision whose text it
repeats, its decisions with their optional combination order, its hand-edited
anchors in `handEdited` and its hand-edited result ranges in
`handEditedRanges`, both always present. Ranges are objects with decimal-string
`begin` and `end` byte offsets, in text order, neither overlapping nor
touching; an empty one is where text was deleted. The text is stored as its
change from the current text before the action: `prefix` and `suffix` are the
byte counts kept from that text and `insert` is the payload between them. Both
counts are the longest possible, so the same two texts always give the same
record. A keystroke therefore stores the typed bytes, not the whole file. The
launch record's earlier text is empty, so it stores its whole text.

The launch record also names, in `alignment`, the identity of the
correspondence algorithm the session aligned with. The default is
`exact-line/6`. Choice and decision IDs come from that algorithm's passages, so
replay refuses a journal whose launch record names another algorithm. A journal
that names `exact-line/3`, `exact-line/4` or `exact-line/5` is refused. Version 5
exists because choice IDs also come from the conflict marker blocks of the
launch result. Version 6 exists because long texts with many changes now align
where version 5 returned one `Ambiguous` passage, and a marker block's sections
come from its own regions.

The checkpoint, written, reviewed and staged revisions are named by their IDs;
replay rebuilds them from the transitions. The review records whether undecided
choices were confirmed, and the staged result its object ID and mode. The three
outcomes record their revision, outcome name and detail. Mutation records add
`mutation` with the mutation's UUID, kind (`publication` or `staging`) and, for
an observation, what inspection saw (`not-attempted`, `unchanged`, `changed` or
`uncertain`). All 64-bit integers are decimal strings. Marker counts are not
recorded: replay scans the restored text.

Only the `open` record stores the captures. They retain all `FileSnapshots`
fields, including provenance, conversion attributes/configuration, per-source
raw and converted bytes, source labels and commits, launch encoding/BOM/newlines,
destination mode and observed file identity. Each record lists all of its
referenced payloads.

The reader validates the version, sequence, hash chain, transaction IDs,
complete frames and every payload before returning success. A final line
without a terminating newline is interrupted pending work and is ignored. A
complete corrupt record, missing payload, repeated transaction or unknown
version returns an explicit error. Prefix records returned alongside an error
are diagnostics, not a successful restore.

## Commit and acknowledgment

Opening a file persists its capture before the model accepts edits. Loading
can still display captured content when this fails, but editing remains
blocked and recovery failure stays visible. A current load can replace its
initial unreadable placeholders with the captured files, including their
pending open records. Recovery retry then commits the captured sources and
result, rather than the placeholders. Pending edits still prevent session
replacement.

For every applied model command other than typing:

1. Write every typed record that is still waiting (see Typing below), so the
   journal keeps the order in which the edits were made.
2. Apply the domain command to a private candidate, retaining the acknowledged
   model state. Text and decisions are one candidate, including undo and redo.
3. Commit and validate all referenced payloads, then synchronize the
   directories that gained an entry.
4. Append one complete journal frame under the store's lease. Flush and
   synchronize the journal file.
5. Publish the candidate to the model, emit change notifications and return
   `Transition::Applied`. This is the acknowledgment boundary.

No such command is acknowledged before step 4 succeeds. Acknowledged always
means durable. Exact manual edits such as a paste, cut or drop, scoped choices
and mapped editing commands serialize their complete resulting draft as
`replace-draft` records. Replay therefore rebuilds the same action order before
applying durable undo and redo records. A draft replacement cannot tell typing
from a choice, so replay takes each revision's hand-edit flags and hand-edited
ranges from its record. Composition/pre-edit stays in the editor as visibly
pending input until it is committed. The desktop editor routes document changes
through the store, and its native undo stack is disabled so editing and scoped
choices share application history.

### Typing

Key presses and committed input-method text are applied before they are
durable and recorded behind the editor (`SessionStore::typeResult`):

1. The edit is applied to the file at once, with its passages left provisional
   (`Realignment::Deferred`). A worker aligns them and installs the map only
   while the revision it was made for is current; work that needs exact
   passages, such as a choice preview, applying a choice or Mark resolved,
   aligns the current revision first.
2. Typed edits of one file form a burst. Every edit after the first joins the
   burst's undo entry (`EditOptions::join`), so one undo takes back the burst.
   A burst ends 500 ms after the last key, 2 seconds after it began, at a typed
   line break (which starts the next burst), and before any other command.
3. When a burst ends, one `replace-draft` record holds its last revision. A
   worker appends the records one at a time, in the order the bursts ended,
   with the same payload, directory and journal syncs as any other record.
   Replay restores the burst in one step with `FileSession::replayDraft`, so
   the recovered history has the same undo entries. A burst that puts back
   everything a record holds, such as a letter and Backspace inside earlier
   hand edits, is dropped with its undo entry, because replay could not make
   that entry.
4. The burst is acknowledged once its record is durable. Until then the
   file's `recoveryState` is `Recording`.

A crash can therefore lose only typing that is not yet acknowledged: the burst
being typed, at most 2 seconds of it, plus bursts whose records are still being
written. A slow disk makes that second part longer, never the acknowledged
part. Closing the window, replacing the session, starting a new store, Save,
undo and every other command first queue the waiting records on the serial
journal worker. Normal operation keeps the interface thread free while command
computation, encoding and persistence run there. Closing drains admitted writes;
a failed record keeps pending input visible and prevents a successful close.
The owned worker has no hard shutdown deadline, so a blocked filesystem can delay
shutdown.

If a typed record fails, the file returns to its acknowledged state, the
failed record keeps its error, and every later typed record of that file, the
current burst included, joins it in the file's pending queue untried. Retry
appends them in their original order under their original transaction IDs, so
nothing is reordered, dropped or appended twice. Other commands that fail use the same queue.

### Failure and retry

On failure the acknowledged revision stays unchanged. `pendingInput`,
`pendingText`, `pendingDecisions`, `recoveryState` and `recoveryError` expose the
retained candidate and failure separately: the newest pending draft, and the
action and error of the oldest pending record. `resultText` and revision roles
continue to describe the acknowledged state. Further commands across the model
are blocked until `retryRecovery` or QML's `retryPendingRecovery` commits every
pending candidate of the file in order.
A stable transaction UUID prevents duplicate appends when a failed flush left
a complete record, even when other records followed it before the retry: the
store remembers every transaction in its journal, syncs the journal again for
the same state and refuses different state under a used ID. The pending input
keeps its encoded record, so the retry appends exactly those bytes. Incomplete
trailing bytes are truncated under the lease before retry. Session replacement and normal window close cannot drop pending input;
the close guard offers Retry or keeps the window open.

Automatic recovery never moves the manual Save checkpoint or implies review,
publication or Git resolution. A manual Save outcome is its own journal
transaction. Later automatic records retain both dirty work and that earlier
checkpoint. Discard commands commit their selected current state before
acknowledgment so earlier retained records cannot become the latest draft.

## Recovery and validation boundaries

`RecoveryStore::read` returns integrity-checked transactions, and `payload`
returns verified bytes. It does not automatically apply them. A restore caller
must validate the complete state schema and the live worktree, operation, disk
and index identities before using recovered work or allowing publication.
Startup inventories inactive stores under the versioned recovery root. A
store's lease prevents another window from adopting an active store. Corrupt,
unsupported or ambiguous records produce diagnostics, never a prefix restore.
Operation identity includes the canonical worktree and Git directory, source
commits, base and rebase context. All captured files must share one session
identity. Unrelated worktrees are not adopted.

Diagnostics for stores that were not adopted remain visible in the session
detail without blocking edits to the current conflict files. Only failures
belonging to files in an adopted store become those files' recovery errors.
An aborted or older operation's store is retained for inspection. To retire
one, close all Branch Truce windows and move its complete `<session-uuid>`
directory outside `<GenericDataLocation>/Branch Truce/recovery/v1/`.
Keep its journal and payloads together; moving the directory back makes it
available for inspection again. A session that finishes cleanly, with every
file resolved and nothing pending or failed, deletes its own store, because it
holds nothing a later launch could restore.

Two windows open on the same operation each keep their own store, because a
store's lease keeps the second window from adopting the first window's
store. A store whose journal holds only launch captures (`open` records) has no
app edit, decision, Save, review or repository outcome. Such a store never
makes the inventory ambiguous, and one that is not adopted is deleted.
Setting a store aside writes an owner-only `set-aside` marker inside it; the
journal and payloads stay in place. Startup skips a set-aside store unless the
user names it, and deletes it once its marker is more than 30 days old.

When two or more matching stores hold app edits, restoration stays blocked
rather than guessing. The current files still open in a new store, and the
diagnostic lists each session UUID with its journal's last change time. The
session loader's `recoveryChoices` lists the same sessions with the paths each one
edited, and the window shows a Restore button for each. To clear the block,
choose a session there, or close every Branch Truce window and start Branch
Truce with `--recovery-session <session-uuid>`. Either way startup adopts that
store and sets aside every other matching store. Naming a set-aside session
the same way removes its marker and restores it, which sets the others aside in
turn. If the named session is not restored, because it does not match the
operation, another window holds it, or its marker cannot be removed, startup
reports why and restores no other store with app edits in its place.
Restoration stays blocked and lists every remaining store with app edits as a
choice, even when only one remains, and none of them is set aside. A single
remaining store that holds only launch captures is still adopted, because it
holds no work to choose between.

The window choice (`chooseRecoverySession`) moves the window to a new store and
reloads the current files through the same restore. It is refused while another
window holds one of the listed sessions, and while this window's own store
already holds app edits, pending input or a running resolution, because the
reload would leave that work in a store nobody chose. The window knows whether
its store holds app edits without reading it: the flag is set as such a record
commits and taken from the store a restore adopts. Those refusals are
immediate. An accepted choice shows the window opening while a worker reads
the window's own store. If that store cannot be read, or holds a record the
window never acknowledged, the window shows its files again and refuses the
choice once the read finishes. The check releases its
locks before the reload, so another window can still take the chosen session
in between; the reload then stays blocked as described above. A `git mergetool`
launcher that waits during the choice stays attached. After the reload its path
is handed to Git again, so Mark resolved releases the launcher instead of
staging the path in the app.

A store can capture a path before Git launches it. Git then moves `MERGED`
aside and copies it back, so the file gets a new inode and new timestamps with
the same bytes. The restore treats only that change as a copy: bytes, mode,
size, device, index entries and conversion policy must all still match the
launch capture, and the files loaded for the restore must already show the
copy. The path keeps a recovery error until a launcher waits on it whose
`MERGED` copy holds the captured launch bytes. A launcher can attach long after
the restore, so Git then inspects the path's index entries and conversion
policy again in the background. The error clears only when the file still has
the identity the restore validated and the index entries and policy still
match the capture. Then the copy becomes the launch destination, and Mark
resolved hands the path back to Git. This happens right after an in-window
choice, or when the launcher attaches to a window it started. Any other change
keeps the error: different bytes, mode or index entries, a changed conversion
policy, or a file, index or policy that changed after the restore, such as a
staged path or a new `core.autocrlf`. A recorded Uncertain outcome also keeps
it: the copy does not become the launch destination, and the error asks to
inspect the repository file and index first. Leaving such a path returns it to
Git unresolved.

The restore adapter replays the existing domain transitions and compares every
complete state with its canonical encoding. This validates the state schema,
enum names, payload references, text changes, revisions and outcome
relationships. Restored files align their sources with the window's
correspondence algorithm, as loaded files do. Records are
applied in journal order, including durable discard transactions. It preserves
the launch capture and the manual Save baseline independently of the current
draft. Restoration does not create a Save checkpoint or a review declaration.

Before adoption, read-only inspection checks the current destination, source
stages or recorded staged object, modes and conversion policy. Validated drafts
whose live disk/index evidence has changed remain visible with recovery errors
and cannot acknowledge edits or claim completion. Pending input from a failed
commit remains distinct from these restored recovery failures. The interface
shows unsaved, review-needed and unresolved status and retains pending text
separately from the acknowledged result.

A restored file's recovery error blocks editing, choices, history and
repository mutations for that file. Other files remain editable, including
after another restart. The session cannot finish while any recovery error
remains. Pending recovery commits still block commands across the shared
store until retry succeeds.

The coordinator commits a mutation intent before admitting publication or
staging, and records its inspection observation before releasing the queue.
These records retain the original target even after cancellation or session
replacement. Mutation observations never replace a later draft or discard.
An interrupted mutation is inspected against disk/index evidence without
retrying or rolling back. Matching result bytes alone cannot establish writer
cleanup or Git resolution; missing completion evidence remains uncertain and
outstanding. Interrupted staging can be recorded as succeeded when the exact
canonical object and mode, conversion policy, written result and recorded
review all match. That recovered observation is committed before the model
exposes resolution. Previously recorded successful outcomes must still match live
disk and index evidence. Reopened undo stacks are not a product guarantee.

The guarantee covers application termination and machine power loss after
acknowledgment, including unsaved edits and decisions, on a file system that
honours fsync on files and directories. Termination before acknowledgment may
recover a complete candidate whose notification had not yet occurred. An
interrupted trailing record is pending, never an acknowledged command. Orphan
payloads left before a record commit are harmless and stay until their store
is deleted or a successful continuation reclaims it.

Before each append the store compares the journal's `fstat` (device, inode,
size, and modification and change times to the nanosecond) with what it saw
when it last verified or wrote the journal, and remembers where the last
complete record ends. A difference, such as a cut or interrupted tail, a
different journal or a rewrite, makes it verify the whole journal as the
reader does, payloads included, before it appends; otherwise it appends
without reading the journal again, so a commit costs the same however long the
journal is. Payloads of records it already verified are not read again. A
rewrite of the same size that lands within the file system's timestamp
granularity of the last append can go unnoticed until the journal is read; the
reader then refuses the changed record. Only the lease holder writes the
journal, so such a rewrite comes from outside the app.
A recovery payload larger than `kMaxRecoveryPayloadBytes` (8388608 bytes) is
refused before it is written. The prior acknowledged record stays in the
journal, and the failure says that pending input is retained.

Commands and typing use one serial worker queue. A command is acknowledged
only after its candidate and encoded transaction commit; the owner thread then
publishes it. Admission bounds both the number of retained jobs and their
conservative byte charge. Refused typing stays pending for retry. A record costs
one journal sync, plus payload and directory syncs when the action adds bytes.

## Continuation and bounded discovery

Before admission exhausts a journal, the domain encodes a complete live checkpoint
and storage publishes it as a new authoritative head. Checkpoint schema 2 retains
immutable captures, every retained history revision, undo/redo cursor, publication
references and outcomes, discard fence, exact review Save eligibility, edited-file
identities and unresolved mutation targets. Import validates text and metadata
before rebuilding maps, including supported files without correspondence. The
configured correspondence algorithm remains owned by pending transactions and is
used for replay and checkpoint self-validation; an identity mismatch is refused.
A checkpoint cannot authorize a review with an older Save.

The replacement preserves retry receipts for uncertain transactions. Payloads and
the new head are synchronized before unreachable payloads are reclaimed. A failed
rename, sync or cleanup retains the prior acknowledgment boundary and pending input;
retry uses the original transaction ID. At most two admitted payload generations
can coexist. If the complete live checkpoint itself exceeds admission, continuation
fails visibly instead of pruning history or dropping unfinished work.

Default per-store limits are 4 MiB per frame, 32 MiB of journal, 16 MiB of retained
record state, 256 MiB of expanded domain state, 8192 transactions, 32768 payload
files and 256 MiB of logical retained storage. Readers enforce the same ceilings.
The current format is version 3; older formats are refused rather than silently
converted.

Discovery streams the inventory with limits of 32 sessions, 65536 directory entries,
16 retained candidates, 1 GiB of physical bytes and 512 MiB of decoded state.
An integrity-checked first-frame hint can exclude another worktree without loading
its payloads. An incomplete or over-budget inventory is refused as a whole;
it never adopts a matching prefix while overlooking another candidate.
