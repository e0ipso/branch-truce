---
type: practice
title: Make conflict choices explicit and reversible
description: >-
  Keep conflict actions, line choices and whole-file replacement distinct,
  inspectable and reversible.
tags:
  - product
  - choices
  - editing
  - undo
kk_schema_version: 3
kk_id: practice-make-conflict-choices-explicit-and-reversible
kk_derived_from:
  - PRD.md
  - src/core/EditingCommands.cpp
  - src/core/EditingCommands.md
  - src/core/SessionState.cpp
  - docs/recovery-journal.md
kk_relates_to: []
kk_depends_on: []
kk_confidence: medium
---
Every Git conflict block can be resolved in the app: launch gives each complete block its own section, so each has working actions and counts once. Offer Use left, Use right, Both and Edit on each unresolved conflict's first Result row. Use left and Use right accept one side and decline the other within that conflict. Both offers either order. Edit places the cursor in the result for manual editing. Once resolved, keep a band that names the outcome. Change offers the four actions again, and the band's Undo is available while that conflict's decision is the newest history entry.

Also offer "Use this side" and "Both" (left first or right first) when the user hovers an unresolved conflict's range in a source pane. They take the same preview and undo path as the Result actions, and a resolved conflict shows none. Offer line Accept and Ignore in the conflict's source context menu only. A line choice leaves the competing contribution's decision alone. Ignore declines an undecided contribution and preserves the current result, including manual edits, unless the decision completes a tied marker block eligible for cleanup. Changing an accepted line to ignored requires undoing the acceptance first. Undoing Ignore makes the line undecided again.

Show the scope of each choice and leave other conflicts available. Preview and confirm any replacement that overlaps manual work. Cancellation preserves text and decisions. When a combination or its target is ambiguous, require direct editing. Undo follows the history stack.

Git's cleanly merged text stays in place during conflict choices. It offers no choice controls or batch actions and carries no marking, so highlight means a conflict or a hand edit. Direct editing and whole-file replacement can change that text. Explain the contributions and manual edits a whole-file replacement would discard, and allow inspection, undo and review before saving.

Scoped Accept, Ignore and resolve using one side in [EditingCommands](../../../../src/core/EditingCommands.cpp) share [SessionState](../../../../src/core/SessionState.cpp) history with manual edits. Undo and redo restore text and decision state together. [SessionModel](../../../../src/app/SessionModel.cpp) commits each completed command, undo and redo across the recovery boundary before acknowledgment. Recovery refuses journals that name an older correspondence algorithm rather than restoring decisions with a different vocabulary. When a scoped choice is absent or cannot be mapped safely, keep it unavailable and leave direct result editing available for otherwise editable files.

`CombineLeftFirst` and `CombineRightFirst` preview both immutable source scopes and require confirmation. `applyChoice` rebuilds that preview at the issued revision and rejects a stale or altered preview. The confirmed combination is one `EditingCommand`, one history entry, and one `replace-draft` recovery transaction.

`previewWholeFile` previews either captured source. `applyWholeFile` applies only the confirmed current revision. Recovered decisions that have no source scope stay unchanged.

<!-- kk:citations:start -->
# Citations

[1] [PRD.md](../../../../PRD.md)
[2] [src/core/EditingCommands.cpp](../../../../src/core/EditingCommands.cpp)
[3] [src/core/EditingCommands.md](../../../../src/core/EditingCommands.md)
[4] [src/core/SessionState.cpp](../../../../src/core/SessionState.cpp)
[5] [docs/recovery-journal.md](../../../../docs/recovery-journal.md)
<!-- kk:citations:end -->
