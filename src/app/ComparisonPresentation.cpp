// Group domain scopes once, leaving only pane geometry and interaction in QML.
#include "ComparisonPresentation.h"
#include "core/SessionState.h"
#include <algorithm>
#include <utility>

namespace branch_truce {
namespace {
QString sideState(const ComparisonContribution &c)
{
    const bool left = c.side == QLatin1String("stage2");
    if (c.state == QLatin1String("accepted"))
        return left ? ComparisonPresentation::tr("Left accepted") : ComparisonPresentation::tr("Right accepted");
    if (c.state == QLatin1String("ignored"))
        return left ? ComparisonPresentation::tr("Left ignored") : ComparisonPresentation::tr("Right ignored");
    if (c.state == QLatin1String("manual"))
        return left ? ComparisonPresentation::tr("Left edited by hand")
                    : ComparisonPresentation::tr("Right edited by hand");
    return left ? ComparisonPresentation::tr("Left undecided") : ComparisonPresentation::tr("Right undecided");
}
// How a decided section was resolved, as resultSections describes it, and
// whether a combination put the right side first.
std::pair<QString, bool> sectionOutcome(const ComparisonContribution &left, const ComparisonContribution &right)
{
    const auto is = [](const ComparisonContribution &c, const char *state) {
        return !c.id.isEmpty() && c.state == QLatin1String(state);
    };
    if (is(left, "manual") || is(right, "manual")) return {QStringLiteral("edited"), false};
    const bool leftKept = is(left, "accepted"), rightKept = is(right, "accepted");
    if (leftKept && rightKept)
        // Without a recorded order the kept text stays in section order, left first.
        return {QStringLiteral("both"), left.order > 0 && right.order > 0 && right.order < left.order};
    if (leftKept) return {QStringLiteral("left"), false};
    if (rightKept) return {QStringLiteral("right"), false};
    return {QStringLiteral("ignored"), false};
}
void appendPaneRange(QVariantMap &ranges, const QString &pane, int begin, int end)
{
    if (begin <= 0 || end < begin) return;
    auto spans = ranges.value(pane).toList();
    const auto span = QVariant::fromValue(QVariantList{begin, end});
    if (spans.contains(span)) return;
    spans.append(span);
    ranges.insert(pane, spans);
}
// The folded row of the marker block holding line first, or 0.
int foldedRow(const QVariantList &blocks, int first, bool markersShown)
{
    if (markersShown) return 0;
    for (const auto &value : blocks) {
        const auto block = value.toMap();
        const auto lines = block.value("markerLines").toList();
        if (!block.value("folded").toBool() || lines.size() < 2) continue;
        const int begin = lines.first().toMap().value("line").toInt();
        const int end = lines.last().toMap().value("line").toInt();
        if (first >= begin && first <= end) return begin;
    }
    return 0;
}
}
int ComparisonRowModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}
QVariant ComparisonRowModel::data(const QModelIndex &index, int role) const
{
    if (index.model() != this || index.column() != 0 || index.row() < 0 || index.row() >= rows_.size()
        || role != Qt::UserRole + 1)
        return {};
    return QVariant::fromValue(rows_[index.row()]);
}
QHash<int, QByteArray> ComparisonRowModel::roleNames() const { return {{Qt::UserRole + 1, "modelData"}}; }
void ComparisonRowModel::stage(const QList<ComparisonRow> &rows, const QString &fileId)
{
    resetting_ = fileId_ != fileId || rows_.size() != rows.size()
        || !std::equal(rows_.begin(), rows_.end(), rows.begin(),
                       [](const auto &a, const auto &b) { return a.choice.id == b.choice.id; });
    changed_.clear();
    if (resetting_)
        beginResetModel();
    else
        for (int row = 0; row < rows.size(); ++row)
            if (rows_[row] != rows[row]) changed_.push_back(row);
    rows_ = rows;
    fileId_ = fileId;
}
void ComparisonRowModel::publish()
{
    if (resetting_) {
        resetting_ = false;
        endResetModel();
        return;
    }
    // One update per changed run retains every unaffected native control and popup.
    for (qsizetype at = 0; at < changed_.size();) {
        const int first = changed_[at++];
        int last = first;
        while (at < changed_.size() && changed_[at] == last + 1) last = changed_[at++];
        Q_EMIT dataChanged(index(first), index(last), {Qt::UserRole + 1});
    }
    changed_.clear();
}
QString correspondenceIdentity(const FileSession &file)
{
    return QString::number(reinterpret_cast<quintptr>(file.current().correspondence.get()), 16);
}
void ComparisonPresentation::publish(Data data)
{
    const auto previousLeft = leftRows_, previousRight = rightRows_;
    data_ = std::move(data);
    ++generation_;
    byId_.clear();
    sections_.clear();
    QHash<QString, qsizetype> sections;
    for (const auto &choice : data_.contributions) {
        byId_.insert(choice.id, choice);
        if (choice.scope != QLatin1String("section")) continue;
        if (!sections.contains(choice.section)) {
            sections.insert(choice.section, sections_.size());
            sections_.append(Section{choice.section, {}, {}});
        }
        auto &section = sections_[sections.value(choice.section)];
        (choice.side == QLatin1String("stage2") ? section.left : section.right) = choice;
        if (choice.mapped && choice.resultLineBegin > 0) {
            section.begin =
                section.begin < 0 ? choice.resultLineBegin : std::min(section.begin, choice.resultLineBegin);
            section.end = std::max(section.end, choice.resultLineEnd);
            // The cursor can select an empty mapping at its line boundary.
            section.selectionEnd =
                std::max(section.selectionEnd, std::max(choice.resultLineBegin + 1, choice.resultLineEnd));
        }
    }
    for (const auto &value : data_.markerBlocks) {
        const auto block = value.toMap();
        const auto owners = block.value("sections").toStringList();
        for (const auto &id : owners) {
            if (!sections.contains(id)) continue;
            auto &section = sections_[sections.value(id)];
            section.marked = true;
            section.sharesMarkerBlock = owners.size() > 1;
            section.begin = block.value("resultLineBegin").toInt();
            section.end = section.selectionEnd = block.value("resultLineEnd").toInt();
        }
    }
    std::stable_sort(sections_.begin(), sections_.end(),
                     [](const auto &a, const auto &b) { return a.begin < b.begin; });
    conflicts_.clear();
    for (const auto &section : sections_) conflicts_.insert(section.id, conflictView(section));
    const auto rowsFor = [&](const QString &side) {
        QList<ComparisonRow> rows;
        for (const auto &choice : data_.contributions)
            if (choice.side == side && choice.scope == QLatin1String("section"))
                rows.append({choice.sourceLineBegin, choice.sourceLineEnd, choice, {}});
        for (const auto &choice : data_.contributions) {
            if (choice.side != side || choice.scope == QLatin1String("section")) continue;
            auto owner = std::find_if(rows.begin(), rows.end(), [&](const auto &row) {
                return row.choice.section == choice.section && row.line <= choice.sourceLineBegin
                    && choice.sourceLineEnd <= row.end;
            });
            if (owner == rows.end())
                rows.append({choice.sourceLineBegin, choice.sourceLineEnd, choice, {}});
            else
                owner->extras.append(choice);
        }
        std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.line < b.line; });
        return rows;
    };
    leftRows_ = rowsFor(QStringLiteral("stage2"));
    rightRows_ = rowsFor(QStringLiteral("stage3"));
    leftRowModel_.stage(leftRows_, data_.fileId);
    rightRowModel_.stage(rightRows_, data_.fileId);
    Q_EMIT changed();
    leftRowModel_.publish();
    rightRowModel_.publish();
    if (previousLeft != leftRows_) Q_EMIT leftRowsChanged();
    if (previousRight != rightRows_) Q_EMIT rightRowsChanged();
}
bool ComparisonPresentation::accepts(const QVariantMap &target) const
{
    return !fileId().isEmpty() && target.value("fileId").toString() == fileId()
        && target.value("revision").toString() == revision()
        && target.value("correspondence").toString() == correspondence()
        && (!target.contains("generation") || target.value("generation").toString() == generation());
}
QVariantMap ComparisonPresentation::choiceTarget(const QString &id) const
{
    const auto found = byId_.constFind(id);
    if (found == byId_.cend()) return {};
    const auto &c = found.value();
    return {{"scope", "decoration"},
            {"fileId", fileId()},
            {"revision", revision()},
            {"generation", generation()},
            {"correspondence", correspondence()},
            {"contributionId", c.id},
            {"side", c.side},
            {"sourceBegin", c.sourceLineBegin},
            {"sourceEnd", c.sourceLineEnd},
            {"resultBegin", c.mapped ? c.resultLineBegin : -1},
            {"resultEnd", c.mapped ? c.resultLineEnd : -1}};
}
QVariantMap ComparisonPresentation::targetAt(const QString &side, int line) const
{
    return targetOnLine(side, line, true);
}
QVariantMap ComparisonPresentation::targetHolding(const QString &side, int line) const
{
    return targetOnLine(side, line, false);
}
QVariantMap ComparisonPresentation::targetOnLine(const QString &side, int line, bool emptyRanges) const
{
    for (const auto &c : data_.contributions) {
        const bool result = side == QLatin1String("result");
        if (result ? !c.mapped : c.side != side) continue;
        const int begin = result ? c.resultLineBegin : c.sourceLineBegin;
        const int end = result ? c.resultLineEnd : c.sourceLineEnd;
        if (begin == end && !emptyRanges) continue;
        if (line >= begin && line < std::max(begin + 1, end)) return choiceTarget(c.id);
    }
    return {};
}
QVariantMap ComparisonPresentation::activeConflict(int line, const QString &generation, bool markersShown) const
{
    if (generation != this->generation()) return {};
    QList<const Section *> conflicts;
    for (const auto &s : sections_)
        if ((s.marked || (!s.left.id.isEmpty() && !s.right.id.isEmpty()))
            && (s.left.undecided() || s.right.undecided()))
            conflicts.append(&s);
    const auto view = [this, &generation, markersShown](const Section *s) -> QVariantMap {
        if (!s) return {};
        QVariantMap ranges;
        const auto resultPane = QStringLiteral("result");
        const bool sharedRawBlock = markersShown && s->sharesMarkerBlock;
        if (!sharedRawBlock) appendPaneRange(ranges, resultPane, s->begin, s->end);
        for (const auto *choice : {&s->left, &s->right}) {
            if (choice->id.isEmpty()) continue;
            appendPaneRange(ranges, choice->side, choice->sourceLineBegin, choice->sourceLineEnd);
            if (sharedRawBlock && choice->mapped)
                appendPaneRange(ranges, resultPane, choice->resultLineBegin, choice->resultLineEnd);
        }
        return {{"section", s->id},         {"fileId", fileId()},
                {"revision", revision()},   {"correspondence", correspondence()},
                {"generation", generation}, {"ranges", ranges}};
    };
    for (const auto *s : conflicts)
        if (s->begin > 0 && line >= s->begin && line < s->selectionEnd) return view(s);
    for (const auto *s : conflicts)
        if (s->begin >= line) return view(s);
    return view(conflicts.isEmpty() ? nullptr : conflicts.first());
}
QVariantMap ComparisonPresentation::conflictView(const Section &s) const
{
    const auto &left = s.left;
    const auto &right = s.right;
    const bool both = !left.id.isEmpty() && !right.id.isEmpty() && left.combinationAvailable
        && right.combinationAvailable;
    // Edit locates the conflict through a mapped scope, the left one first.
    const auto edit = left.combinationAvailable ? left.id : right.combinationAvailable ? right.id : QString{};
    const auto label = left.id.isEmpty() ? right.label
        : right.id.isEmpty()             ? left.label
                                         : tr("%1 and %2").arg(left.label, right.label);
    // A line choice can decide one side while the other stays open.
    const bool leftOpen = left.id.isEmpty() || left.undecided();
    const bool rightOpen = right.id.isEmpty() || right.undecided();
    const auto decided = !left.id.isEmpty() && !right.id.isEmpty() && leftOpen != rightOpen
        ? QString::fromLatin1(leftOpen ? "right" : "left")
        : QString{};
    return {{"section", s.id},
            {"label", label},
            {"left", left.id},
            {"right", right.id},
            {"useLeft", !left.id.isEmpty() && left.available},
            {"useRight", !right.id.isEmpty() && right.available},
            {"both", both},
            {"edit", edit},
            {"decided", decided}};
}
QVariantMap ComparisonPresentation::resultSections(bool markersShown) const
{
    QVariantMap decisions, actions;
    for (const auto &s : sections_) {
        int first = -1;
        for (const auto *c : {&s.left, &s.right})
            if (c->mapped && c->resultLineBegin > 0 && (first < 0 || c->resultLineBegin < first))
                first = c->resultLineBegin;
        if (first < 0) continue;
        // An empty range after a last line without a line ending lies on that line's
        // bottom edge, past the last row; its band and actions sit on the last row.
        if (data_.resultLines > 0) first = std::min(first, data_.resultLines);
        if (!s.left.undecided() && !s.right.undecided()) {
            const auto row = foldedRow(data_.markerBlocks, first, markersShown);
            const auto key = QString::number(row > 0 ? row : first);
            if (decisions.contains(key)) continue;
            const auto state = s.left.state == QLatin1String("manual") || s.right.state == QLatin1String("manual")
                ? QStringLiteral("manual")
                : s.left.state == QLatin1String("accepted") || s.right.state == QLatin1String("accepted")
                ? QStringLiteral("accepted")
                : QStringLiteral("ignored");
            const auto label = s.left.id.isEmpty() ? sideState(s.right)
                : s.right.id.isEmpty()             ? sideState(s.left)
                                                   : tr("%1, %2").arg(sideState(s.left), sideState(s.right));
            const auto [outcome, rightFirst] = sectionOutcome(s.left, s.right);
            decisions.insert(key, QVariantMap{{"state", state},
                                              {"label", label},
                                              {"section", s.id},
                                              {"outcome", outcome},
                                              {"rightFirst", rightFirst},
                                              {"undo", data_.undoSections.contains(s.id)},
                                              {"conflict", conflicts_.value(s.id)}});
            continue;
        }
        // A conflict's actions sit on its first Result row: the opening marker
        // line, folded or shown, or the first row of its range without markers.
        const auto key = QString::number(s.marked && s.begin > 0 ? s.begin : first);
        auto conflicts = actions.value(key).toList();
        conflicts.append(conflicts_.value(s.id));
        actions.insert(key, conflicts);
    }
    return {{"decisions", decisions}, {"actions", actions}};
}
}
