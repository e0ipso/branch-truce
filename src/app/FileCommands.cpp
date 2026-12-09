// File commands change the selected file's result, Save it, discard it or Mark it resolved.
#include "FileCommands.h"
#include "CommandFeedback.h"
#include "NavigationTargets.h"
#include "QtText.h"
#include "ResultEditorAdapter.h"
#include "Selection.h"
#include "mergetool/MergetoolSession.h"
#include "publication/ResolutionPublisher.h"
#include "session/SessionStore.h"

namespace branch_truce {
using qt_text::utf8;
namespace {

bool scalarBoundary(const QString &value, int offset)
{
    return offset >= 0 && offset <= value.size()
        && !(offset > 0 && offset < value.size() && value.at(offset).isLowSurrogate()
             && value.at(offset - 1).isHighSurrogate());
}
}

FileCommands::FileCommands(SessionStore &store, const Selection &selection, ResultEditorAdapter &editor,
                           ResolutionPublisher &publisher, const MergetoolSession &mergetool, CommandFeedback &feedback,
                           QObject *parent)
    : QObject(parent),
      store_(store),
      selection_(selection),
      editor_(editor),
      publisher_(publisher),
      mergetool_(mergetool),
      feedback_(feedback)
{
    connect(&editor_, &ResultEditorAdapter::typed, this, &FileCommands::typeResult);
    connect(&editor_, &ResultEditorAdapter::edited, this, &FileCommands::editResult);
    connect(&editor_, &ResultEditorAdapter::editRejected, this,
            [this] { feedback_.report(Transition::InvalidAnchor); });
    // A publication step can end the resolution or ask for confirmation.
    connect(&publisher_, &ResolutionPublisher::changed, this, &FileCommands::resolutionChanged);
    connect(&publisher_, &ResolutionPublisher::markersBlocked, this,
            [this](const QString &id, quint64 revision, quint64 count, quint64 line, const QString &message) {
                feedback_.showMarkers(message, id.toStdString(), revision, count, line);
            });
    connect(&store_, &SessionStore::replaced, this, &FileCommands::resolutionChanged);
    // Whether a reload applies follows the selected file and every resolution outcome.
    connect(this, &FileCommands::resolutionChanged, this, &FileCommands::destinationReloadableChanged);
    connect(&selection_, &Selection::changed, this, &FileCommands::destinationReloadableChanged);
    connect(&store_, &SessionStore::fileStored, this, [this](int row, SessionStore::Action action) {
        const auto &file = store_.files()[static_cast<std::size_t>(row)];
        if (action == SessionStore::Action::ManualSave)
            feedback_.show(tr("Draft saved in Branch Truce; repository file unchanged."));
        else if (action == SessionStore::Action::DiscardToCheckpoint)
            feedback_.show(discardedMessage(file));
        else if (action == SessionStore::Action::DiscardToStaged)
            feedback_.show(stagedDiscardMessage());
    });
}

bool FileCommands::acknowledge(QFuture<Transition> result, const QString &failure, std::function<void(bool)> finished)
{
    if (result.isFinished()) {
        const bool succeeded = feedback_.report(result.result());
        if (finished) finished(succeeded);
        return succeeded;
    }
    feedback_.show(tr("Command pending. Waiting for durable recovery."));
    result.then(this, [this, failure, finished = std::move(finished)](Transition outcome) {
        if (outcome != Transition::Applied && outcome != Transition::NoChange && !failure.isEmpty())
            feedback_.show(failure);
        else if (outcome != Transition::Applied
                 || feedback_.message() == tr("Command pending. Waiting for durable recovery."))
            feedback_.report(outcome);
        if (finished) finished(outcome == Transition::Applied || outcome == Transition::NoChange);
    });
    return true;
}

bool FileCommands::resolutionConfirmation() const { return publisher_.confirmationPending(); }
QString FileCommands::resolutionFileId() const { return publisher_.confirmationFileId(); }
QString FileCommands::resolutionRevision() const { return publisher_.confirmationRevision(); }
bool FileCommands::resolutionBusy() const { return publisher_.busy(); }
bool FileCommands::destinationReloadable() const { return publisher_.canReloadDestination(selection_.id()); }

std::optional<CommandTarget> FileCommands::admit(const QString &fileId, const QString &revision, CommandCheck check)
{
    const auto checked = checkCommand(store_, selection_.fileId(), editor_.composing(), fileId, revision, check);
    if (const auto *refused = std::get_if<Transition>(&checked)) {
        feedback_.report(*refused);
        return std::nullopt;
    }
    return std::get<CommandTarget>(checked);
}

std::optional<ResultEdit> FileCommands::resultEdit(const CommandTarget &target, int begin, int end,
                                                   const QString &replacement)
{
    const auto old = utf8(target.file->current().draft.text);
    if (begin > end || !scalarBoundary(old, begin) || !scalarBoundary(old, end)
        || QString::fromUtf8(replacement.toUtf8()) != replacement) {
        feedback_.report(Transition::InvalidAnchor);
        return std::nullopt;
    }
    return ResultEdit{{static_cast<std::size_t>(old.left(begin).toUtf8().size()),
                       static_cast<std::size_t>(old.left(end).toUtf8().size())},
                      replacement.toUtf8().toStdString()};
}

bool FileCommands::editResult(const QString &fileId, const QString &revision, int begin, int end,
                              const QString &replacement)
{
    const auto target = admit(fileId, revision, CommandCheck::Edit);
    const auto edit = target ? resultEdit(*target, begin, end, replacement) : std::nullopt;
    return edit && acknowledge(store_.editResult(fileId.toStdString(), target->revision, *edit));
}

bool FileCommands::typeResult(const QString &fileId, const QString &revision, int begin, int end,
                              const QString &replacement)
{
    const auto target = admit(fileId, revision, CommandCheck::Edit);
    const auto edit = target ? resultEdit(*target, begin, end, replacement) : std::nullopt;
    return edit && feedback_.report(store_.typeResult(fileId.toStdString(), target->revision, *edit));
}

bool FileCommands::recordTyping() { return store_.recordTyping(); }

bool FileCommands::undo(const QString &fileId, const QString &revision)
{
    const auto target = admit(fileId, revision, CommandCheck::Current);
    return target && acknowledge(store_.undo(fileId.toStdString(), target->revision));
}

bool FileCommands::redo(const QString &fileId, const QString &revision)
{
    const auto target = admit(fileId, revision, CommandCheck::Current);
    return target && acknowledge(store_.redo(fileId.toStdString(), target->revision));
}

bool FileCommands::saveDraft(const QString &fileId, const QString &revision)
{
    const auto target = admit(fileId, revision, CommandCheck::CurrentSupported);
    if (!target) return false;
    const auto &[file, expected] = *target;
    if (file->publication().checkpointed(expected)) return feedback_.report(Transition::NoChange);
    return acknowledge(store_.recordCheckpoint(fileId.toStdString(), expected, Outcome::Succeeded),
                       tr("Draft save failed. The edited result is still available."));
}

bool FileCommands::markResolved(const QString &fileId, const QString &revision, bool confirmUndecided)
{
    const auto target = admit(fileId, revision, CommandCheck::CurrentSupported);
    if (!target) return false;
    const auto &[session, expected] = *target;
    if (launchPending(*session)) return false;
    const auto started = publisher_.start(fileId.toStdString(), expected, confirmUndecided);
    const auto firstMarker = started.markers ? started.markers->first() : std::nullopt;
    if (started.markers && firstMarker)
        feedback_.showMarkers(started.detail, fileId.toStdString(), expected, started.markers->count(),
                              firstMarker->line + 1);
    else
        feedback_.show(started.detail);
    // Starting drops the parent staging offer and can ask for confirmation.
    Q_EMIT resolutionChanged();
    return started.transition == Transition::Applied || started.transition == Transition::NoChange;
}

bool FileCommands::reloadDestination(const QString &fileId, const QString &revision)
{
    const auto target = admit(fileId, revision, CommandCheck::CurrentSupported);
    if (!target || launchPending(*target->file)) return false;
    const auto started = publisher_.reloadDestination(fileId.toStdString(), target->revision);
    feedback_.show(started.detail);
    Q_EMIT resolutionChanged();
    return started.transition == Transition::Applied;
}

bool FileCommands::launchPending(const FileSession &file)
{
    const auto path = QByteArray::fromStdString(file.path());
    if (!mergetool_.blocks(path)) return false;
    // A launched path waits for the hand-back of an earlier path, not for a launch.
    feedback_.show(mergetool_.hasWaiter(path)
                       ? tr("Git launched this path. Try again once Git has staged the earlier path. It is not resolved.")
                       : tr("Waiting for Git to launch this path. It is not resolved."));
    return true;
}

void FileCommands::cancelResolution() { publisher_.cancelConfirmation(); }

bool FileCommands::showFirstMarker()
{
    const auto *file = store_.file(selection_.id());
    // A pending draft in the editor has other offsets than the current revision.
    if (!file || feedback_.markerBlocker().isEmpty() || !editor_.attached() || store_.pendingDraft(file->id()))
        return false;
    const auto first = file->markers().first();
    const int cursor = first ? utf16Offset(file->current().draft.text, first->bytes.begin) : -1;
    if (cursor < 0) return false;
    editor_.setCursorPosition(cursor);
    return true;
}

QString FileCommands::discardedMessage(const FileSession &file) const
{
    return !file.facts().unsaved
        ? tr("Discarded unsaved changes. Draft saved in Branch Truce; repository file unchanged.")
        : tr("Discarded unsaved changes and restored the initial result. It is still unsaved, and the repository file "
             "is unchanged.");
}

QString FileCommands::stagedDiscardMessage()
{
    return tr("Discarded the draft. The result staged in Git is current again; the repository file is unchanged.");
}

bool FileCommands::discardUnsaved(const QString &fileId, const QString &revision)
{
    const auto target = admit(fileId, revision, CommandCheck::CurrentSupported);
    return target
        && acknowledge(store_.discardToCheckpoint(fileId.toStdString(), target->revision),
                       tr("Discard was not completed. The restored result is shown until retry finishes it."));
}

bool FileCommands::discardToStaged(const QString &fileId, const QString &revision)
{
    const auto target = admit(fileId, revision, CommandCheck::CurrentSupported);
    if (!target) return false;
    if (!target->file->publication().staged() || !target->file->publication().stagedVerified()) {
        feedback_.show(
            tr("Discard was not completed. No verified result staged in Git to return to, so the draft is kept."));
        return false;
    }
    auto command = store_.discardToStaged(fileId.toStdString(), target->revision);
    if (command.isFinished() && command.result() == Transition::Blocked) {
        feedback_.show(
            tr("Discard was not completed. No verified result staged in Git to return to, so the draft is kept."));
        return false;
    }
    return acknowledge(
        command, tr("Discard was not completed. The draft is kept until retry finishes the discard."),
        [this, fileId, revision](bool succeeded) { Q_EMIT stagedDiscardFinished(fileId, revision, succeeded); });
}

bool FileCommands::loadLargeFile(const QString &fileId)
{
    const auto *file = store_.file(fileId.toStdString());
    const auto target = admit(fileId, file ? QString::number(file->current().id) : QString{}, CommandCheck::Current);
    return target && acknowledge(store_.loadLargeFile(fileId.toStdString()));
}

bool FileCommands::retryPendingRecovery(const QString &fileId)
{
    if (editor_.composing()) return feedback_.report(Transition::Blocked);
    return acknowledge(store_.retryRecovery(fileId.toStdString()));
}
}
