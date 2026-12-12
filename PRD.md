# Branch Truce product requirements

## Problem, user, and confirmed direction

The user keeps an IDE for its conflict resolver and wants to stop paying for an IDE they otherwise do not need. They need a standalone Linux app that lets them understand competing contributions, compose the intended result, and return to their ordinary work. The known audience is this user; broader audience needs remain unconfirmed.

Confirmed direction:

- Run as a standalone Linux app launched from the user's existing Git workflow, including use as the configured Git merge tool.
- Work entirely offline, without an account, sign-in, subscription, or payment flow. The user opens directly into their conflict-resolution work.
- Resolve text conflicts encountered while merging and rebasing in the first release. Other operations, including cherry-picking and applying stashed changes, remain unconfirmed scope.
- Present all currently conflicted files together in one session, with a useful file list and visible progress.
- Show two read-only source versions around an editable result in the center. Clearly identify each source for the current merge or rebase so the user can tell whose contribution they are choosing.
- Let the user choose individual lines or whole sections from either source and edit the result directly. All three are required for the first release. Code checks remain in their usual editor.
- Use mouse controls with basic editing shortcuts in the first release. Full keyboard operation belongs to the second iteration.
- Search within files, wrap long lines for reading, and reveal spaces or tabs in the first release.
- Let the user inspect the common earlier version on demand, when available, without keeping an additional pane permanently visible.
- Let the user save unfinished work as a draft inside Branch Truce without changing the repository file or declaring it resolved. A separate "Mark resolved" action preserves the draft, writes the reviewed result to the repository file, and marks it resolved in the user's existing Git workflow, without requiring a separate Save first.
- Resume completed, acknowledged edits and choices after closing the app or an application crash, including edits not manually saved. Recovered drafts not manually saved remain visibly unsaved; pending input is identified separately.
- Let the user save reviewed results and return to their usual workflow to continue the operation and commit.
- Handle text conflicts first. Unsupported rename-specific, deletion, image, file-type, permission, and conversion cases must prominently say they require handling outside the app, both beside the file and in the session summary. They never count as resolved merely because the app cannot handle them. A text file is not unsupported merely because it was renamed earlier; resolving disputes about moves or destinations is outside the first release.

Success means the user can replace the resolver they retain today and understand the result they take back to their usual workflow. They can complete supported work, account for unfinished or unsupported files, and resume an interrupted session. Completing every visible decision does not establish that the content is correct.

Detecting changes made in other apps and offering a comparison to reconcile them are outside the first release.

## Conflict-resolution experience

The confirmed first-release capabilities, including the source arrangement and understandable source identities, are required. Second-iteration capabilities and candidate conveniences remain separate. Additional recommendations are labeled explicitly.

### Understand the versions before choosing

The first release shows two read-only source versions around an editable result in the center. Label all three clearly. Identify each source truthfully for the user's task, using meaningful names and version descriptions when branch names alone are insufficient. Left/right position and labels such as "mine" cannot carry the whole explanation. If identity is uncertain, make that uncertainty visible.

Show corresponding passages together with enough surrounding text to judge them. Highlight only what needs the user's attention: conflicts and the user's own edits. Text Git merged cleanly carries no highlight, so a highlight always means a decision is needed or the user changed the text. Distinguish competing changes, removals within a conflict and the user's own edits using more than color. Word-level highlighting should reveal differences within a line without suggesting that every highlighted word has a separate acceptance control.

Let the user compare the result with either original source throughout review. Access to the common earlier version on demand is required for the first release when that version is available. The user can show it for context and hide it to return to the main comparison. Explain when that context is unavailable. Do not consume permanent reading space with it unless the user chooses to view it.

### Make choices without losing intent

Opening a file preserves its current content, including any work already done before launch. Do not silently replace existing manual edits or previously combined changes with an earlier version. If the app cannot safely connect a source choice to the current result, explain that limitation and keep direct editing available for otherwise supported text.

A choice exists only for a Git conflict: a region Git could not merge, shown as a conflict-marker block in the file Git gave the app. When that file has no conflict markers, a conflict is a region where both sources changed the common earlier version. Without a common earlier version, as when both sides added the same file, every differing region is a conflict. Every Git conflict can be resolved in the app: each one offers the actions below, whatever the surrounding text looks like. Everything else is Git's merge result. It stays visible and editable, but it is not a choice, has no choice controls, carries no highlight, and never counts as outstanding work.

Each conflict offers four actions on the result, with understandable labels and mouse controls: Use left, Use right, Both, and Edit. Use left or Use right resolves the conflict with that source's contribution and declines the other. Both takes the two contributions in an order the user picks. Edit places the cursor in the conflict so the user can write the result by hand. The effect of each action must be clear before use. A resolved conflict stays marked in the result with a label that says how it was resolved, a Change action that offers the four actions again, and an Undo action for that conflict's latest decision while nothing newer follows it.

Both shows which contribution comes first and lets the user choose the other order when order affects the combined text. The user can edit the result after any action. Do not disguise omitted overlapping edits or duplicated text as a clean combined decision. The user can inspect and revise the outcome before saving.

A conflict can contain several judgments. The user can resolve the whole conflict with one action, choose individual lines from either source, and edit the result directly. The user can also resolve an unresolved conflict in the side pane where they look: pointing at the conflict's highlighted range offers taking that side or both, with the same previews and undo as the actions on the result. Resolved conflicts and text Git merged cleanly offer no such controls. Accept and Ignore for an individual line are available only from that line's context menu. Line choices make it possible to retain selected lines from both contributions without first taking the whole conflict. Show which lines or conflict a choice affects and leave other choices available. When one source removed text, the controls for that removal stay reachable at the place the text was removed, both inside the file and at its end. Ignore declines a line's contribution: it leaves the current result text unchanged, including manual edits, and applies only to an undecided contribution. To change an accepted line to Ignore, the user first undoes the acceptance; undoing Ignore makes that contribution undecided again. Additional word-level selection controls remain a candidate convenience. Choosing a source after manual editing must make any replacement of those edits understandable and reversible.

If a choice overlaps manually edited text, preview the exact replacement and require confirmation before applying it. Cancelling leaves text and decisions unchanged. Taking both contributions has an explicit order; if later edits make that order ambiguous, show a new preview rather than guessing where to insert text. Undo and redo follow the order of actions; changing an earlier decision does not selectively remove text through later manual edits.

Undo and redo should restore both the visible text and whether the affected conflicts and line choices remain unresolved. Include manual edits, individual-line choices, conflict actions, and whole-file choices. Recommend retaining this ability through saving while the current session stays open. Restoring unfinished edits and decisions after leaving is required; retaining the complete undo history after reopening remains a candidate convenience.

### Keep broader choices separate from conflicts

Git's merge result needs no decision. Do not offer bulk actions that take Git's cleanly merged changes from the left, right, or both sources, and do not show those changes as conflicts or count them in progress, readiness, or conflict navigation.

Offer a whole-file choice using either source. Explain that it replaces the result for that file and gives up the other source's contributions, including any manual changes it would replace. Let the user inspect the proposed replacement, undo it, and review before saving.

Keep next/previous unresolved-conflict navigation distinct from navigation through all differences. Let the user reach the next unfinished file and return to saved or reviewed files. Closing and reopening the file list does not finish the session or lose the user's place.

## Reading and supported text challenges

Search within files, line wrapping, and controls to reveal spaces or tabs are required for the first release. Let the user search the sources and result with a clear search scope and wrap long lines to read them without changing the text. Keep sufficient context around distant changes. Repeated passages must not make a choice appear attached to the wrong passage. When correspondence is uncertain, keep the original context accessible and avoid implying certainty.

Let the user show or hide visible indications of spaces and tabs while reviewing a difference. Changes involving only whitespace must remain discoverable, and hiding the indications must not mark those changes resolved. These are reading capabilities, not code checks.

Recommended supported examples include competing edits within one line, additions beside other additions, removals within otherwise supported text, mixed contributions within a region, empty text, repeated passages, and changes far apart in a file. Removing text within a supported file does not mean handling a deleted-file conflict.

Empty content, unavailable earlier context, and content that cannot be opened are different experiences. Explain which applies. Difficult cases and usable reading limits still need validation against the user's files; this draft makes no size or speed promise.

The first release supports mouse controls and basic editing shortcuts for working in the result, including copying, pasting, undo, and redo. Full keyboard operation across files, comparisons, conflict choices, review, and saving belongs to the second iteration. Recommend visible focus, text labels, and status indicators whose meaning does not depend on color. Further assistive reading needs remain unconfirmed.

## User journeys

These journeys show how the confirmed needs and recommended interactions fit together.

### Resolve mixed work and return to the usual workflow

The user launches Branch Truce from their existing Git workflow while their work has several conflicted files. They enter the session directly, without sign-in or payment, and can work without an internet connection. The session shows every current file, identifies supported text work, and prominently calls out outside-app work. The user opens a supported file, checks the source identities, and inspects the first unresolved conflict.

They resolve one conflict with Use left, then choose Both, left first, in a different conflict. They inspect the order and edit the result to retain only the intended text. Each resolved conflict keeps a label that says how it was resolved; on the first one they choose Change and pick Use right instead. They can save their progress while work remains. Once the result is ready, they compare it with its sources and review the complete file. They choose "Mark resolved" when satisfied. The app saves the current result and marks the file resolved in their existing Git workflow. If conflicts remain unresolved after manual editing, the user first confirms that the reviewed result is intentional.

They repeat this across the current session. When Git's merge tool launched the app, one information notice says that Git is waiting, and after each "Mark resolved" the app selects the next file Git launches. Before leaving, they see what is saved and reviewed and what remains outstanding. They run code checks in their regular editor and return saved reviewed results to their usual workflow for continuation and commit. Branch Truce does not claim to have checked the code or finished that wider work.

### Recover from an overbroad choice

The user manually edits a conflict and later considers replacing the whole file with one source. The app explains the replacement and lets them inspect it. After trying it, they undo and recover the edited result and the conflicts that were still unresolved. They can continue reviewing without reconstructing their work from memory.

### Finish supported work while an unsupported file remains

The user saves and reviews two text files. A renamed file and an image conflict still require outside handling. Their file notices remain prominent, and the session says that supported text work is complete while two files remain outstanding. Leaving the app does not relabel those files or imply that the wider operation is ready to continue.

## Progress, saving, and handoff

Recommend plain, separate answers to the user's questions: Which conflicts are still unresolved? What has changed without being saved? What content is saved? Which latest results have I reviewed? What needs handling outside the app? These meanings can coexist for one file. A saved draft can still contain unresolved conflicts, and a file with every conflict resolved can still need review.

Save preserves a draft inside Branch Truce without declaring it resolved or reviewed. The repository file stays unchanged. Clearly say "Draft saved in Branch Truce" so the user knows other tools still see the previous repository content. This behavior is the same when launched directly or through Git's merge-tool workflow. An unfinished draft must never be published as an apparently finished replacement merely because the user saved it.

After reviewing the result, the user chooses "Mark resolved." This is the explicit declaration that the displayed result has been reviewed; reading or saving alone does not set reviewed status, and there is no separate review-only action in the first release. Mark resolved saves the latest draft, writes the result to the repository file, and marks the file resolved in the existing Git workflow. A separate Save is not required, and merely changing the app's progress indicator is not enough. A reviewed result can remain unresolved if writing or resolving fails; show which step failed. The action does not continue the wider operation or create a commit. Once every conflict in a file is resolved and no conflict markers remain, show the file as ready to mark resolved, in the file list and beside the result, so the user knows Mark resolved is the remaining step. Being ready is not review and changes neither the repository file nor Git. An undo that reopens a conflict or brings back a marker removes the ready indication. When Git's merge tool is waiting for the app, show that once, as information rather than as an error. After Mark resolved, select the file Git launches next, unless the user has chosen another file in the meantime.

If conflicts remain unresolved, ask the user to confirm that the current result is their intentional, reviewed resolution before saving and marking the file resolved. Cancelling leaves the current text and choices unchanged. Confirming accepts the reviewed result as the resolution for the file; the user does not have to resolve the remaining conflicts with conflict actions after resolving the text by hand.

A later edit means the changed content needs review again and must not retain a misleading resolved status. If an earlier result remains ready in Git, clearly distinguish it from the newer draft with "Earlier result staged; current draft not applied." This is outstanding work that blocks a successful finish. The user may explicitly leave after a warning, but the app must not imply that their latest edits will be committed. Do not silently change Git's earlier resolution merely because the user edits or undoes inside the app.

Before handoff, show the current session's saved results, outstanding decisions, unsaved changes, review still needed, failures, and outside-app work. Offer a route to each outstanding file. Any ordinary finish action must warn about unfinished work. The user can deliberately leave to handle it elsewhere without a success claim.

The session covers the work launched into it. It makes no promise about conflicts that might appear after the user continues elsewhere. Continuing and committing remain in the user's usual workflow.

## Failure and recovery expectations

Restoring unfinished work after closing the app or an application crash is required. Every completed edit or choice acknowledged by the app must be recoverable, including edits not manually saved. An input or composition still shown as pending has not completed and may need repeating after a crash. Do not acknowledge completed editing while its recovery copy is missing or failing. This promise covers an application crash, not machine power loss or failed storage hardware. Recovered edits that were not manually saved remain visibly unsaved; recovery does not claim that they were reviewed or resolved. Deliberately discarded work must not be presented as the current result.

The user must be able to distinguish unsaved, saved-but-unresolved, and resolved work. Merely opening or inspecting work must not change the user's content or make choices for them. Switching files or closing the app must not silently lose unsaved edits or pending input; wait for pending work or offer an explicit discard. Explain save, leave, and discard consequences, including which earlier saves will remain.

If saving fails, say which file failed, keep its edited result available, leave its unsaved warning visible, and offer retry or a safe way to remain in the session. Saving one file successfully must not conceal another failure.

If saving the draft during "Mark resolved" fails, preserve the edited result and leave the repository unchanged. If writing the repository result fails, keep any successfully saved app draft and leave the file unresolved. If the repository result is written but marking it resolved cannot finish, show that it is written but still unresolved and offer retry. Show the current result as resolved only after writing and resolving both succeed. A saved app draft, a written repository result, and a resolved file are distinct outcomes.

If a file cannot be read or the session cannot show expected work, explain the problem and keep it outstanding. A blank view is not evidence of an empty file, no conflicts, or completion. If recovery cannot restore expected work, explain what is missing and keep the affected file outstanding. Never produce a false claim of recovered, saved, reviewed, or resolved work.

## Observable acceptance examples

Checks of confirmed requirements apply unconditionally, including the source arrangement and source identities. Any explicitly labeled recommendations remain proposals.

1. **All current work stays visible.** With three supported files and one unsupported deleted-file case, the file list includes all four. Saving the three supported results leaves a prominent session warning and a file-level notice requiring outside handling.

2. **Choices work at both sizes.** Within one conflict, the user can resolve the conflict with Use left, Use right, Both, or Edit on the result, take selected lines from left and right through each line's context menu, take a side or both by pointing at the conflict in a side pane, and edit the result directly. A line choice leaves other lines available for a separate decision. Use left resolves the conflict with the left contribution and declines the right. Undo restores the previous result and choices. These actions leave other conflicts and Git's cleanly merged text alone, and Git's cleanly merged text offers no choice controls.

3. **Both has an inspectable order, and resolved conflicts stay visible.** With two competing additions, the user chooses Both, left first, then can see and change the order, remove duplication, and edit within the combined region before saving. The resolved conflict keeps a label naming its order. Change offers the four actions again, and Undo restores the conflict as unresolved. The app does not claim that taking both proves correctness.

4. **Broad choices are recoverable.** After a manual edit, the user previews a whole-file choice and sees that the edit would be replaced. Undo restores it. A file whose only differences Git merged cleanly offers no bulk choice and no conflict, and shows as ready to mark resolved.

5. **Saving and resolving are separate choices.** The user can save a draft with unresolved conflicts and continue working; the repository file is unchanged and the draft remains visibly unresolved. The user chooses "Mark resolved" to declare review of the displayed result. The latest draft is saved, the repository file is written, and the file is resolved in Git without a prior Save. Save alone does not mark it reviewed or resolved. Editing again creates a newer draft, invalidates its review, and prominently distinguishes it from any earlier result still staged in Git.

6. **Reading supports difficult text.** With repeated passages, a long line, and a whitespace-only difference, the user can identify the intended region, search within the sources and result with a known scope, wrap the long line, and reveal spaces or tabs. Changing these reading aids leaves the text and resolution decisions unchanged. Sources remain read-only.

7. **Source views, identity, and earlier context are required.** During both merging and rebasing, two read-only source views surround the editable result in the center. Source descriptions let the user identify each contribution even without useful branch names. The user can show the common earlier version on demand and hide it without losing their current result or choices. Unavailable earlier context is explained rather than shown as an invented empty version.

8. **Mouse controls and editing shortcuts are usable.** The user can select a file, inspect sources, resolve a conflict, review, and save using mouse controls. While editing the result, familiar shortcuts support copying, pasting, undo, and redo. Full keyboard operation is not a first-release acceptance requirement. Recommended focus and outstanding-work indicators remain understandable without their colors.

9. **Failures stay outstanding.** A failed draft save leaves the edited result available and unsaved. A failed repository write during "Mark resolved" keeps the saved app draft, if available, while the file remains unresolved. If the repository write succeeds but resolving fails, show "written, unresolved" rather than success. A file that cannot open keeps an explanation and outstanding warning rather than appearing complete.

10. **Handoff describes only this session.** With one reviewed result written and resolved in Git, one saved unfinished app draft, and one draft not manually saved, the summary distinguishes all three. A file with a newer draft than the result staged in Git is also outstanding and blocks a success claim. The user can explicitly leave after a warning. The summary makes no claim about later conflicts or checks in their usual editor.

11. **Unfinished work resumes.** With completed edits and choices in several files, closing and reopening the app restores them, including edits not manually saved. Terminating the app after it acknowledges an edit or choice has the same outcome. Pending input may need repeating. Recovery failures are visible; recovered drafts not manually saved still need Save, and unfinished files remain unresolved.

12. **Access requires no account or connection.** Without an internet connection or an account, the user can launch a session, compare sources, choose changes, edit, save, mark files resolved, and resume unfinished work. No sign-in, subscription, or payment flow interrupts these actions.

13. **Ignore decides against a contribution without changing the result.** With a line still present in the current result and an undecided source proposal to remove it, choosing Ignore from that line's context menu keeps that line and marks the contribution decided. Other conflicts and lines keep their state. Existing manual edits stay unchanged. Undo restores the ignored contribution to undecided. If the removal was already accepted, the user first undoes that acceptance before choosing Ignore.

14. **Manual resolution can finish with conflicts still unresolved.** The user edits the intended result directly and chooses "Mark resolved" while some conflicts remain unresolved. The app asks them to confirm the current result is intentional. Cancelling keeps the text and choices unchanged. Confirming saves that result and marks the file resolved in their Git workflow without requiring further conflict actions.

15. **Drafts survive merge-tool cancellation.** Launched as Git's merge tool, the user saves an unfinished draft and leaves without resolving. Git does not receive that draft as a finished result. Reopening Branch Truce restores the saved draft, regardless of the repository file's return to its pre-launch content. While Git waits for a launched file, one information notice says so. After the user marks that file resolved, the selection moves to the next file Git launches.

16. **Existing work and manual edits are preserved.** A file already edited before launch opens with that content intact. After further manual editing, a source choice that would replace those edits shows a preview. Cancelling changes nothing; confirming and undoing restores both text and decision states.

17. **Unsupported operations and file disputes stay explicit.** A launch for an operation outside the supported merge/rebase scope explains the limitation and does not apply misleading source labels or enable resolution. Unsupported move/removal, file-type, permission, or conversion cases stay visible as outside-app work. Supported text preserves its declared format when written.

## Second iteration

Full keyboard operation across file navigation, source comparison, conflict choices, review, and saving belongs to the second iteration. The first release retains mouse controls and basic editing shortcuts.

## Candidate conveniences

Additional word-level picks, remembered pane arrangements, an alternate result position, complete undo history after reopening, and automatic movement after a choice may reduce effort. Validate them against real conflicts after the reference interaction and safety requirements are usable. Automatic movement must not interrupt combining or editing a region. None is agreed scope; individual-line choices, whole-section choices, direct editing, and recovery of unfinished edits and decisions are already required.
