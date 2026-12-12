# Qt Quick editor selection experiment

The initial editor selection experiment chooses **Qt Quick Controls TextArea in plain-text mode**, with a C++
QQuickTextDocument adapter, as the foundation for the merge editor. This keeps the
locked C++20, Qt Quick and Kirigami stack. The standalone experiment imports
Kirigami, uses its theme, and links no product targets.

## Product comparison

The product comparison view integrates that foundation in `src/ui/ComparisonView.qml`. Resizable
left-source, editable-result and right-source panes retain their reading space
when the source-choice controls are hidden. Headers identify the side and display
the captured verified merge or rebase label. Captured blob identities have full
commit/blob details in their tooltip and accessibility description. Sources come
from immutable session captures, while the result comes from the current draft,
initialized with the launch-time working file. Showing earlier-version context,
resizing panes and revealing choices preserve the result and selection. An absent
earlier source is explained; a present empty earlier source remains available.

Source-choice rows come from typed C++ list models. An update publishes both
panes' joined data together and changes only affected rows when their identities
remain stable. Unchanged controls retain focus and open menus. Precise-choice
menu delegates are created when their menu opens, rather than on every edit.

Paths and captured identities render as plain text, including in native tooltips.
Controls with custom labels leave their native backing text empty because a
style can retain an unused label that would otherwise interpret markup.

Every pane has a line-number gutter. The `LineGutter` component sits inside the
pane's Flickable as a sibling of the TextArea, so the result TextArea is still
the Flickable's content child, and the TextArea pads its text by the gutter's
width. `TextBlocks` (`src/ui/TextBlocks.h`) reads block positions from the
QQuickTextDocument, so each line of the file gets one number and wrapped
continuation lines get none. Between the numbers and the text the gutter keeps
a column, `markerSlot`, for per-line glyphs. Its
y coordinates are the editor's: place an item at the y of
`editor.positionToRectangle(position)`, using the gutter's `rows` for the blocks
near the view. Code and numbers use `Kirigami.Theme.fixedWidthFont`. Tab stops
use the measured advance of four spaces in that font.

Each visual code row, including a wrapped continuation, has the fixed-width
font's line spacing plus `Kirigami.Units.mediumSpacing`. The owning `TextBlocks`
applies that extra distance with the public `QTextBlockFormat::LineDistanceHeight`
to each document block, including blocks created by edits or replacement. The
glyph and cursor rectangles retain their native height; the next visual row
starts after the added distance. Block extents, gutter slots, folded rows,
connectors, synchronized scrolling and the pane minimum account for that distance.
This is row spacing, independent of the separate alignment-padding prototype;
it inserts no text or alignment blocks.

Qt reports these block-format changes as document changes, advances its own
document revision and marks the document modified. `TextBlocks` preserves the pre-format modified flag, skips formats
already in place, and queues reformatting after document changes. The result
flushes that pending work when the editor reports a completed text change, before
the adapter restores a cursor and viewport after replacing the text. A guard
prevents formatting notifications from scheduling another formatting pass. Its opt-in spacing disables native document undo before applying formats:
the sources are read-only and the result already uses application-owned history.
The result adapter compares raw text before capturing a change, so formatting
creates no draft revision, decision, recovery transaction or application undo
entry. Clearing the spacing removes its line-height properties. No full-buffer
text replacement is used for spacing. Text padding and gutter insets also leave
the stored bytes unchanged.

Only Git's conflicts are choices; a range Git merged cleanly has no row,
control or cue. Every complete conflict-marker block of the launch result is one
conflict with its own section. A block that no candidate section fills gets a
section derived from the source text Git copied into its two regions (see
`src/core/EditingCommands.md`), so each block has all four actions and counts
once. Each unresolved conflict shows Use left, Use right, Both (a menu
with Left first and Right first) and Edit on its first Result row:
`ConflictActionRows` places `ConflictActions` at the trailing edge of the text
in view on the folded marker row, on the opening marker line while the markers
are shown, or on the first row of the conflict's range without markers. They
take no row of their own and accept keyboard focus. An empty range after a last
line without a line ending has no row, so its actions and resolved band sit on
the last row. All four call
`window.choose`, which previews through `ChoicePreviewFlow::previewChoice` and
applies through `applyChoice`, the one path for every conflict action. Use left
and Use right are ResolveUsingSide for that side's section, Both is the
combination in the chosen order, which always opens the replacement dialog, and
Edit places the result cursor at the start of the conflict's mapped range,
showing the markers first when that range is folded.

A resolved conflict keeps its band: `ResolvedBands` puts a label on the first
row of its Result range, at the trailing edge of the text in view, over the
range's accepted or hand-edited fill. The label comes from the `outcome` of
`ComparisonPresentation::resultSections`: "Resolved: <side>" for one accepted
side, "Both: <first>, then <second>" in the recorded combination order, or
"Edited", with the source names of the pane headers. Change shows the
conflict's four actions again on the same row, through the same choice path.
Undo is the shared history undo. It shows only while the newest history entry
changed that conflict's decisions, which `SelectedFile` finds by comparing the
current decisions with those of the entry undo would restore.

Source panes reserve no column. `ChoiceLane` holds
one `SourceConflictActions` per source range and one `ChoiceMenu` per source range, and the source editor's right-click, hold,
Menu and Shift+F10 routes open the menu of the range under the line. An empty
range (a deletion) has no line: a pointer within a small distance of its rule,
where the line backgrounds and connector bands draw it, opens its menu, and the
line after the rule does not. The rule after a last line without a line ending
is line count + 1, on the last row's bottom edge. Hover uses the same hit zone,
so it highlights a deletion from its rule; a line highlights only a range
that holds it. Menu and Shift+F10 reach an empty range with the cursor at its
boundary. The menu lists
Accept and Ignore for each line of the range, then the conflict's actions.
Decided ranges keep their menu. The number gutter keeps one state glyph; full
decisions remain inspectable there. Both source lanes sit in one
`scopedChoices` item laid over the panes. Hiding the choices hides the range
menus, the hover actions and the Result actions without changing the panes'
widths or heights.

`SourceConflictActions` shows "Use this side" and "Both" (a menu with Left
first and Right first) at the pane edge that faces the result. They sit on the
first row of an unresolved conflict's range that is wholly in view. That is the
range's first row until the pane scrolls it out of view. Then `ChoiceLane`
moves the actions to the first row of the range that the view still holds. It
reads the hovered row from the source text's existing hover observer, so hover
still reaches the text. The observer maps the pointer's scene position into
the text, so the hovered row stays right in a scrolled pane. The actions show
while the pointer is on the range or on the actions, or while an action has
focus. Enablement comes from `ComparisonPresentation::conflicts` for the range's
section (`useLeft`, `useRight`, `both`), and `open` is true while a side is
undecided. A resolved conflict and a range Git merged cleanly show nothing. The
actions emit the `chosen` signal of the range menu, which goes to
`window.choose` and the one choice path. They show their icons only when their
text does not fit. Line Accept and Ignore stay in the range menu.

Diff colours come from the selected file's `passages` and `regions`. Only conflicts and hand edits
are marked. A line gets one kind: conflict, or manual when a hand-edited result
region covers it. Remaining result marker blocks and stray marker lines retain
their warning kind. Only sections Git left in conflict have choices, so their
undecided ranges take the conflict kind in the panes and connector bands. Ranges
Git merged cleanly have no kind: no background, glyph, connector band or word
highlight, and hovering such a line highlights nothing. A passage can hold
clean lines beside a conflict, so `PaneMarks::conflictPart` clips it before it
gets a band or a gap. In a marker block the part keeps the block's result lines
and the side's lines that map into the block. Elsewhere it keeps the lines that
have a state and the result lines of their conflict. The earlier-version
pane holds no conflicts and has no marks. Accepted/ignored styling is
projected separately, with precise line decisions taking precedence over a
section's state and manual edits and marker warnings retaining their precedence.
Where the other side of a conflict has lines this pane
lacks, the line boundary gets a gap rule; a range Git merged cleanly gets none. A
`LineBackgrounds` layer under each TextArea paints them with the
`Kirigami.Theme` roles in `docs/ui-design.md`, spanning whole blocks so wrapped
lines stay covered. It never sets character formats. The `markerSlot` shows the
matching glyph (`!`, `m`, and `−` for the gap at the empty end of a conflict). Correspondence with the
left, right or both captured sources and the full decision description are in
the number/glyph tooltip and accessible description, without extra columns.
The same layer highlights the lines of the
navigation target in all panes with `highlightColor`. Source lines come from the
target's region, or else from mapping its result lines through that source's
passages. The highlight stays when the result selection changes. Hovering a
coloured passage or its connector band temporarily uses that same highlight.
Keyboard focus on a conflict action or an open range menu does the same;
leaving restores the navigation highlight. These decorations do not move the cursor or alter choices.

The result folds each block that `markerBlocks` marks `folded` into one row:
a block of the current revision that `FileSession::markerSections` ties to the
choice sections it encloses, so its marker lines are still the ones Git wrote.
`TextBlocks.hidden` receives the opening and closing marker lines and their
expected text. While both endpoints match, it hides every block after the
opening line through the closing line with `QTextBlock::setVisible`. The opening
line stays in the layout as a single non-wrapping row, covered by `FoldedRows`
with the label "Unresolved conflict" in DemiBold and `negativeTextColor`
(elided to the width the row's actions leave, and the actions go icon-only
before they reach the full label), or,
when a line choice decided one side of a conflict in the block, a label that
names the decided side and the open side; the conflict's actions sit on the
same row. The gutter keeps the opening line's number and `!` glyph
on `negativeBackgroundColor`; the next number skips the rest of the block.
Block formatting refreshes layout without editing text. The buffer, positions
and line numbers stay the document's, so Save, recovery and Mark resolved see
the same text either way. Each side's passages inside the folded block share
one conflict band from the side's conflict lines to the block's row. The cursor
skips both the row and its hidden lines: a key steps over them, a move by lines
keeps its column, and a selection set by code ends on its anchor's side. A hand
edit that changes a marker line's text or joins it to a neighbour unties its
block from its sections, so the block's lines show; undo restores the text and
the fold with it. Show conflict markers in the file toolbar's overflow menu
shows every raw block, and Find or Go to line on a folded line turns it on.
Each region also carries `markersRemain`, true while a block that encloses its
section remains.

The panes highlight syntax with KF6 SyntaxHighlighting. The controller gives
the documents of the left, right, earlier and result panes one `PaneHighlighter`
each (`src/highlighting/PaneHighlighter.h`). It is the only code that sets character
formats on those documents. Their own QML layers draw the line backgrounds and
whitespace markers. The selected file's `fileName` picks the definition through
`Repository::definitionForFileName`, so `app.py` gets Python and `README.md`
Markdown. A name with no definition, such as a `.txt` file, gets no syntax
formats, and its highlighters stay attached so decorations drawn through
`PaneHighlighter::setDecorations` still apply. The view passes
`Kirigami.Theme.backgroundColor` to `setSyntaxBackground` when it loads and
whenever the colour scheme changes. A background with HSL lightness below one
half selects Breeze Dark, any other Breeze Light. A highlight pass changes
formats only. The result's edit capture compares the document text with the
text it last loaded or captured, so the pass adds no revision and no recovery
transaction (`app.syntax-highlighting`).

Selecting a file opens it at its first undecided region. Replacing the document
text leaves the editor's cursor at the end of the file, which would scroll the
result there. The controller moves the cursor to the start of the first
undecided region instead, or to the start of the file when there is none, and
publishes that region as `editorPlacement`. The view puts the region's first
line on a reference row that every pane shares. The row sits three lines below
the top, or a quarter of the shortest pane if that is less. Each file opens as
an unsupported placeholder while its captures load, so the controller places it
again once the loaded file replaces the placeholder.

Scrolling one pane scrolls the others. The view takes the line on the reference
row of the pane the user scrolls and maps it through that side's passages to the
result, then from the result through each other side's passages. Each other pane
scrolls to put its line on the same row. An equal passage maps line by line. Any
other passage maps proportionally between its boundaries, so an ambiguous one
scrolls smoothly instead of jumping. When the leading pane passes lines another
pane lacks, that pane holds still. When the other pane has the extra lines, it
skips them. A side without passages maps proportionally over the whole text, and
the earlier version scrolls with the rest while it is shown. A pane leads only
while the user drags, flicks or wheels it, drags its scroll bar, or has keyboard
focus in its text. A relayout that moves some other pane does not lead. A guard
keeps the panes being moved from leading in turn, so every pane settles in the
same event-loop turn. Find and within-file navigation bring the other panes
along. Rows are not padded to line up, so below the reference row the panes
drift apart wherever one side has extra lines.

The result supports pointer selection, native copy/paste shortcuts, toolbar
copy/paste and a context menu. Undo and redo use the shared text-and-decision
history. The adapter observes completed native key, IME and clipboard operations
as edits, keeping intermediate document notifications out of the journal. A
cut, paste or drop is one command, acknowledged once its record is durable. Key
presses and IME commits are typing: they apply at once, join a burst that one
undo takes back, and are acknowledged once the burst's record, written behind
the editor, is durable (docs/recovery-journal.md, Typing). A failed commit
keeps the pending input visible and blocks further edits until recovery is retried.
Source comparisons and view changes do not replace that pending draft.

## Candidates and decision

- TextArea inherits TextEdit's document, selection and input APIs and adds Quick
  Controls styling. The experiment demonstrates the required integration
  boundaries on the installed runtime. It is the selected foundation.
- Bare TextEdit shares those underlying mechanisms. It would need more desktop
  control styling without removing the adapter work. It was assessed through the
  shared API, not a separate comparative performance run.
- KTextEditor offers a mature editor, but its View is a QWidget. A supported Quick
  embedding, event, focus and rendering arrangement has not been demonstrated.
  It is not selected within the locked Quick interface. It was assessed from its
  documented boundary, not installed or benchmarked.

TextArea still needs application-owned gutters, correspondence, navigation,
search controls, input scheduling, pending/error presentation and history. Syntax
highlighting does not establish merge correspondence.

## The experiment fixture

The standalone fixture behind this record, in `tests/fixtures/editor/`, was
removed: it exercised its own copies of the adapter, recovery sink and position
mapping rather than the product, so a passing run said nothing about the
application. The observations below are the record of its last runs. The
product's editor adapter, input-method handling and recovery are tested in
`tests/app`, and `performance.workloads` measures loading and typing in the
real window ([tests/fixtures/performance/README.md](../tests/fixtures/performance/README.md)).

## Observed contracts

On Tuxedo OS 24.04.4, GCC 13.3, Qt 6.10.2 and Kirigami 6.24.0, the baseline
reports 8 assertions and the adapted experiment 158 assertions, both with zero
failures. QML lint produces no diagnostics, and the C++ build uses `-Wall
-Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`.

Permanent regressions also check failed redo persistence, retrying the same
redo, replacing the redo branch with a new command, rejecting reversed ranges
and unsupported choices without mutation, and acknowledging recovered input
only once across repeated retries.

### Text and positions

The baseline `Aé😀é\n` occupies 11 UTF-8 bytes and 7 editor UTF-16 units. The
mapping includes the end boundary, round-trips every scalar boundary in both
directions, and rejects interior UTF-8 bytes, split surrogates, unpaired
surrogates, malformed UTF-8 and out-of-range positions. Combining marks remain
separate scalar boundaries; cursor movement may instead follow grapheme clusters.
Joined emoji, Arabic, tabs, repeated passages and a final newline round-trip.
Offsets are logical text positions, independent of wrapping or bidi screen order.

`QTextDocument::toPlainText()` normalizes NBSP to a space, confirmed by the
baseline. The adapter reads `toRawText()` and projects paragraph separators to
LF, preserving NBSP. Literal CR, U+2028 and U+2029 are refused rather than silently
normalized. UTF-8 must decode and re-encode identically, and a scratch document
must round-trip each accepted string. The result conversion layer must handle
CRLF/encoding metadata explicitly; literal separator support needs a lossless
projection before those files can be edited. These are component integration
limits, not permission to silently normalize a repository file.

The command fixture checks a captured revision and exact UTF-8 range before
replacement. A command against a deleted anchor is rejected without searching
for nearby repeated text. Unequal insertions, explicit partial-line fixture
choices and a confirmed insertion of the second side after a manual edit are
reversible. The experiment supplies known ranges and confirmation; it does not
implement stable anchor transformation, insertion affinity, diffing or ambiguity
resolution. Those remain merge-engine responsibilities.

### Composed and basic input

Repeated native `QInputMethodEvent` pre-edit updates change neither committed
text nor acknowledgment count. A commit with a new pre-edit produces exactly one
command, leaves composition active, and cancellation adds none. IME replacement
is captured after the complete event and translated against the prior UTF-8
buffer. Choices are blocked during composition.

Key insertion, Backspace, selection, copy, cut and paste use the real TextArea.
Insertion and deletion are separate acknowledged commands; wrapped paste/cut
operations each produce one command. An event-delivery guard groups intermediate
native notifications and filters formatting/pre-edit noise. Product menus,
shortcuts, drag/drop, middle-click paste and any other mutation path must use the
same transaction boundary. Arbitrary QML edits must not bypass it. This experiment
covers explicit event and menu wrappers, not every desktop input route.

### Application history

Native QTextDocument undo is disabled. Ctrl-Z routes to application history;
redo and menu commands must route there too. The history restores text plus both
contribution decisions in stack order. Ignore changes only its decision. Manual
editing preserves accepted decisions; undoing an explicitly confirmed second-side
combination restores both its prior manual text and decisions. Branching history
truncates redo. The command fixture deliberately has no Git, Save or publishing
operations, and does not persist reopened undo history.

Undo, redo and choices replace the whole document text. For the file already
shown, the controller keeps the cursor, the selection and the result scroll
position across that replacement. Lines the line correspondence keeps equal split
the replacement into separate changed ranges, so text between two changes is part
of neither. Offsets before a changed range stay, offsets after it move with the
text, and offsets inside it go to the end of its new text. An offset at an
insertion point moves past the inserted text, as it does when typing. The
viewport moves only when the cursor would otherwise leave the view.
A newly selected file still opens at its first undecided region.

### Reading aids

The QML scene has labeled read-only sources around the result, external line and
section action labels, and optional earlier-version context. The runner verifies
read-only input refusal, wrapping through increased layout height, scoped search
of a repeated passage, selection preservation when earlier context is hidden,
word highlighting with both background and underline, and QTextOption space/tab
markers. Text and decisions remain unchanged and no history command is added.
Action labels illustrate gutter placement; they are not wired product controls.
The experiment has no aligned rows, real correspondence, scrolling synchronization
or earlier source content. The product comparison view has all of them except
aligned rows. Search here uses the selected document only.

### Recovery acknowledgment

Initial persistence failure keeps editing disabled. Successful native input is
visible before persistence but is acknowledged only after the sink accepts the
complete text-and-decisions state. Failed persistence freezes the visible pending
buffer, exposes a pending status, leaves acknowledgment/history unchanged, and
blocks further edits, choices and undo. A new reader restores the previous
acknowledged state. Retry persists and acknowledges the retained input exactly
once. A failed choice or undo does not apply it. An unavailable directory exercises
real I/O failure separately from injected transaction failure; corrupt payloads
are rejected. No repository files are touched.

The disposable sink uses a versioned JSON envelope, SHA-256, owner-only permissions
and QSaveFile with direct-write fallback disabled. The observed run performed 26
snapshot writes with a maximum of 116526 ns, a single local sample, not a latency
budget or crash-durability result. It persists entire states to make ordering
observable. It is **not** the ordered recovery journal required by TECH_SPEC.md.
Source/launch identity validation, payload bounds, complete-record handling,
explicit Save checkpoints, durable discard, crash injection and publication
recovery still need implementation and verification. Recovery status always says
unsaved; it implies neither review nor Git resolution.

## Integration and platform gates

On macOS the experiment's checks are covered only by CI, with the Fusion style
and offscreen Qt. The `git config` lines for a macOS install are in
[mergetool.md](mergetool.md#use-it-on-macos); they keep the Linux arguments.

Add coverage for all native mutation routes.
Representative editor, correspondence, Git and recovery measurements, including long lines, are in tests/fixtures/performance/evidence.md. The enforced envelope is documented in [resource limits](resource-limits.md). Replace full-buffer snapshots,
linear offset scans and whole-text rerendering before production-scale use.
Implement acknowledgment queuing and normal-close/file-switch behavior, including
explicit disposition of pending composition. Do not infer support for arbitrary
text merely from a successful QString conversion.

This run used Qt's software offscreen platform. Synthetic IME events validate the
Qt event API, not a physical keyboard, IBus/Fcitx candidate window or real input
context. Kubuntu 26.04 and Tuxedo OS Wayland sessions still need physical composed
input, clipboard/selection, pointer selection, scrolling, bidi hit testing,
scaling, Breeze/dark theme and accessibility checks. The product comparison
keeps these platform obligations.

## Primary API references

- [TextEdit](https://doc.qt.io/qt-6/qml-qtquick-textedit.html) documents the inherited
  editing, composition, selection and plain-text APIs.
- [QQuickTextDocument](https://doc.qt.io/qt-6/qquicktextdocument.html) exposes the
  underlying document for C++ integration and formatting.
- [QTextDocument](https://doc.qt.io/qt-6.10/qtextdocument.html#toRawText) documents
  raw extraction, plain-text normalization and native undo control.
