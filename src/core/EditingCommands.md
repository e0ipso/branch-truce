# Scoped choices and application history

`choiceTargets` (ChoiceCatalogue.h) groups differing passages between the two
immutable captured sides into sections and creates choice targets only for Git
conflicts. A section belongs to a conflict when it lies inside a conflict-marker
block of the file Git launched. When that file has no markers, a section is a
conflict when both sides differ from the common earlier version; without one
(add/add), every section is a conflict. Every other differing passage is Git's:
it has no target, decision, navigation stop or count. Readiness, the Mark
resolved confirmation, file status and the conflict stepper count unresolved
conflicts only. Each nonempty source line of a conflict has a stable byte-range
decision ID. Section controls share those IDs with their line controls. An empty
source scope represents a deletion and has a section control, without a
misleading individual-line control. It anchors at its line boundary, including
the boundary after the last line at end of file, and the app places its controls
on that boundary rule rather than on a neighbouring line. Equal source passages
have no choice controls. The catalogue stores a linear number of targets and
decision references.

New repository loads scan the launch conflict markers, then initialize decisions
for conflicts only, before the first recovery record. Conflict identity follows
the launch blocks, not the current result text. Recovery refuses a journal
made with an older correspondence algorithm, so it never mixes old and new
choice IDs. Direct editing remains available for supported results.

Every complete launch block has a section. Git can merge a neighbouring line
cleanly with the help of the earlier version, so a section made from the
left-versus-right diff can reach past the block and have scopes that do not map
into the launch result. A block that no such candidate section fills gets a
derived one instead. Its left scope is the range of the left source that Git
copied into the ours region, and its right scope is the range of the right
source that Git copied into the theirs region. Each range is found by
comparing the source with the launch result in which every block keeps only that
region, and it counts only when it is unique. That view leaves out orphan
marker lines. A block that holds an orphan line gets no derived section, and
an orphan line elsewhere does not stop the other blocks from getting one. The
derived section uses the
same IDs as any other section, so line picks and decisions work unchanged. A
candidate section whose scope clashes with a derived scope is superseded: it
leaves the catalogue, gets no decision and keeps no anchor. A block with
no unique source range, or whose two regions are both empty, keeps the candidate
sections. Blocks that candidates already fill, including blocks that hold
several sections, keep their sections and IDs. A block counts as one conflict.

Every conflict action reaches the engine through one path: the QML
`window.choose` request, `ChoicePreviewFlow::previewChoice` and `applyChoice`,
then `planChoice` (ScopedChoicePlanner.cpp). The Result pane's Use left and Use
right are ResolveUsingSide for that side: it accepts the selected source and
ignores its competitor in that conflict in one history entry. On a resolved
conflict, one with no undecided contribution on either side, the band's
Change offers them again, and a section's ResolveUsingSide replaces the
conflict's current result with the chosen side's text. Inside an intact
marker block the chosen side's region is replaced and the marker cleanup drops
the other region. Otherwise the two section anchors must share one range or
meet, and that text is replaced. Where they meet, the chosen side's anchor
takes the text and the other side's anchor is left empty beside it, also when
the chosen anchor was empty at the start of the other text. A range they share
stays shared, as after a first choice. Text that holds manual work needs
confirmation. Accept, Ignore and line scopes still refuse decided
contributions, and so does a section whose competitor is still open. Both is
CombineLeftFirst or CombineRightFirst. When the first side's text ends without
a line ending, the combination adds one before the second side's text, so no
two lines join. Edit takes the same path, places the
cursor in the conflict's result range for manual editing and changes no text.
The hover actions on an unresolved conflict's source range, "Use this side" and
"Both" in either order, act on that side's section and use the same path.
Line-level Accept and Ignore come only from the source context menus and use the
same path. `previewChoice` binds the action to the current revision and
registered source anchor. Accept changes only its mapped range. Ignore changes
only undecided decisions and preserves every result byte, unless it completes a
marker section as described below. A line resolution requires exact matching
competing line ranges. Ambiguous or invalidated mappings require direct editing.

A marker section is a complete conflict-marker block whose marker lines and
base text match a block in the launch result, together with the choice
sections it encloses. Either its two side regions hold exactly the mapped
scopes of one section, a derived section included, or Git wrote several sections into one block around
lines both sides share: then each side region holds one mapped scope of every
section, in the same order and with the same lines around them on both sides.
A deletion counts only strictly inside its region, between lines both regions
share. One at a region's edge, or shared lines that differ, leave the block
untied. `FileSession::markerSections` lists them. When a command
decides the last open contribution of a marker section and each of its
sections has an accepted contribution, the same history entry deletes the
block's marker lines, its base text and the text of its ignored contributions.
Of the shared lines Git copied into both sides, one copy goes. One undo brings
back the markers, text and decisions together. The cleanup uses the sections
that the command was planned with. A combination can leave the theirs scope
empty at the edge of its region, where the edited text alone no longer shows
the tie. The markers stay while any
contribution of the block is undecided, and when both sides of any section are
ignored. Deleting text cannot reorder
it, so it works only while the left text kept comes before the right text
kept. When an earlier section keeps right text and a later section keeps left
text, or a combination put a section's right text first, the same history
entry instead replaces the whole block with each section's kept text in
section order, left before right within a section unless that section's
combination order says otherwise, between single copies of the shared lines.
`CorrespondenceMap::rebuilt` moves each kept scope's anchor with its text and
leaves each ignored one empty beside its section's text, so undo, redo and
recovery replay restore the same text and decisions. A hand edit to a marker line or to the base text orphans
the block.
Git ends a side's last line before it writes the next marker line. In a block
at the end of the result, the line ending after a side whose source has no
final newline is not that side's text, so the side's region holds its scopes
without it. The cleanup keeps that line ending only between the left text and
kept right text after it, so the chosen text keeps its side's final newline
state.
Ignored text that holds a hand edit or pre-launch work keeps the whole block.
In all these cases the markers stay for direct editing and keep blocking Mark
resolved. A deletion side fills only an empty region. A preview's `MarkerEffect` says when a choice removes the
markers.

A source deletion uses the mapped competing section as its replacement range
and validates both anchors. It cannot infer a deletion range from neighboring
text. In a marker section only the competing anchor is checked, because
`markerSections` already requires it inside the block: exactly that side's
region when the deletion's insertion point sits past the end marker, or one
scope of that region when Git wrote the section between shared lines. Accept never silently replaces an accepted competing contribution.
A section choice unmaps the line anchors inside it, so an accepted line of
another section is located by its side's section anchor instead. The accept
is refused when neither anchor is mapped or the located range overlaps.
Undo the intervening actions, or resolve the conflict again with Use left,
Use right or Both, to change an earlier accepted decision.

Overlapping manual work requires an exact before/replacement preview and
confirmation. `applyChoice` regenerates and compares that preview at its issued
revision, so confirmation cannot authorize stale or modified content. Cancel
changes neither text nor decisions.

`EditingCommand` is the shared value interface for mapped edits and explicit
decision updates. `FileSession::applyCommand` validates all current registered
targets, UTF-8 boundaries and nonoverlapping edits before publishing one history
entry. Two edits can start at one offset only when one inserts text there and
the other replaces a nonempty range; the inserted text comes first. It
supports planners that need several ranges or ordered decisions.
Its explicit `WholeFile` scope requires one full-result edit and confirmation,
so whole-file choices do not depend on an uncertain passage mapping.

`previewWholeFile` offers either captured source, including an empty source,
without requiring an earlier version. It shows the complete current and proposed
result, every differing passage including pre-existing and manual work, and the
source contributions with their current and proposed decisions. The chosen
source's recorded contributions become accepted; the other source's become
ignored. Previous combination orders are cleared. Earlier recovered drafts keep
their exact decision vocabulary, and decisions without a source scope remain
unchanged. The preview's note tells the app to explain the text and contributions given up.

Previews carry no sentences. A `ChoiceNote` or `WholeFileNote` says
what an applicable preview does or why one was refused, and the app turns it
into translated text (src/app/EngineText.cpp).

Whole-file confirmation regenerates and compares the entire preview, including
session, file, source identity and current revision. Cancellation changes no text,
decisions or history. Stale or modified previews require renewed inspection.
One shared `EditingCommand` replaces the full result and decisions atomically.
The model persists it through the existing `replace-draft` recovery transaction
before acknowledgment. Undo and redo restore complete text and decisions through
the same boundary, including after journal replay. A failed commit retains the
complete pending candidate for retry. Replacement leaves Save, review and Git
resolution as separate actions.

There are no batch commands. Ranges Git merged cleanly are not choices, so Git's
merge result stays as it is unless the user edits it or replaces the whole file.

`CombineLeftFirst` and `CombineRightFirst` preview both immutable source scopes
in their stated order. A line pairs with exactly one mapped competing line in
the same section; a section pairs with its competing section. A unique identical
result range takes priority over adjacent ranges. Without an exact match, a
unique adjacent range is required. The two sides of a marker section sit apart,
across its separator line, and still pair with each other: the combination
fills the first side's region and empties the other before the markers go.
In a block Git wrote around shared lines, the shared lines and the other
sections lie between the two scopes, so the combination edits only the two
scopes, each with its own side's text, and records the order. The block keeps
its markers until every section is decided and then resolves with this
section's text in that order. Unequal overlapping ranges, repeated passages
without unique correspondence, and replacements that would erase unselected
contributions require a larger safe scope or direct editing.

The preview captures the source order, exact current and proposed text, affected
result range and whether that scope includes manual or pre-existing work.
Concatenation preserves the selected bytes, including final-newline behavior;
it does not silently deduplicate or claim a correct merge. Every combination
requires confirmation. Cancelling changes nothing, and applying regenerates the
whole preview to reject stale or modified content. A new preview can reorder
decided scopes or replace later overlapping edits. It records both contributions
as accepted with explicit order 1 and 2, while preserving all other decisions.
Adjacent already-present contributions are replaced atomically rather than
appended a second time. Manual edits outside the displayed range remain intact.

Manual edits use exact UTF-8 byte ranges. The Qt adapter converts scalar-safe
UTF-16 document changes to those ranges and disables the document's native undo
stack. Toolbar and standard keyboard undo/redo use the same FileSession history
as choices. Text, decisions and correspondence restore together with fresh
revision identities; Save retains that history. A resolved conflict's Undo is
this history's undo, offered only while that conflict's last decision is the
newest entry. Its Change issues a new previewed choice and never rewrites
history.

SessionModel executes each operation on a private candidate. Manual edits,
choices and generic mapped commands persist complete `replace-draft` recovery
transactions before acknowledgment. Undo and redo have their existing durable
actions. Journal replay reproduces the same text, decision and history order.
A failed recovery commit retains the candidate visibly pending, keeps the last
acknowledged state unchanged and blocks further commands until retry succeeds.
Restored, unsaved and uncertain publication states remain separate from choices.
