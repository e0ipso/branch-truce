// Computes comparison pane line marks, folds and navigation ranges.
#include "PaneMarks.h"
#include "TextBlocks.h"
#include <QJSValue>
#include <QMap>
#include <QSet>
#include <algorithm>
#include <optional>

namespace branch_truce {
namespace {
int number(const QVariantMap &map, const char *key) { return map.value(QLatin1String(key)).toInt(); }
QString string(const QVariantMap &map, const char *key) { return map.value(QLatin1String(key)).toString(); }
}
void PaneMarks::setPresentation(ComparisonPresentation *comparison)
{
    if (presentation_ == comparison) return;
    disconnect(presentationConnection_);
    presentation_ = comparison;
    if (comparison)
        presentationConnection_ = connect(comparison, &ComparisonPresentation::changed, this, &PaneMarks::refresh);
    refresh();
    Q_EMIT presentationChanged();
}
void PaneMarks::setMarkersShown(bool shown)
{
    if (markersShown_ == shown) return;
    markersShown_ = shown;
    refresh();
    Q_EMIT markersShownChanged();
}
void PaneMarks::refresh()
{
    QVariantMap marksByPane;
    for (const auto &side :
         {QStringLiteral("stage2"), QStringLiteral("stage3"), QStringLiteral("result"), QStringLiteral("earlier")})
        marksByPane.insert(side,
                           presentation_ ? marks(side, presentation_->passages(), presentation_->contributions(),
                                                 presentation_->handEditedLines(), presentation_->markerBlocks(),
                                                 presentation_->markerOrphans())
                                         : marks(side, {}, {}, {}, {}, {}));
    const auto fold = folds(presentation_ ? presentation_->markerBlocks() : QVariantList{}, markersShown_);
    const auto sections = presentation_ ? presentation_->resultSections(markersShown_)
                                        : QVariantMap{{"decisions", QVariantMap{}}, {"actions", QVariantMap{}}};
    const bool mc = lineMarks_ != marksByPane, fc = fold_ != fold, sc = sections_ != sections;
    lineMarks_ = marksByPane;
    fold_ = fold;
    sections_ = sections;
    if (mc) Q_EMIT lineMarksChanged();
    if (fc) Q_EMIT foldChanged();
    if (sc) Q_EMIT sectionsChanged();
}
int PaneMarks::rank(const QString &kind)
{
    if (kind == QLatin1String("markers")) return 6;
    if (kind == QLatin1String("conflict")) return 5;
    if (kind == QLatin1String("manual")) return 4;
    if (kind == QLatin1String("accepted") || kind == QLatin1String("ignored")) return 3;
    return 0;
}
namespace {
QVariantList range(int first, int end) { return {first, end}; }
}
QList<ComparisonContribution> PaneMarks::stylingRegions(const QList<ComparisonContribution> &contributions)
{
    QSet<QString> lineSections;
    for (const auto &r : contributions) {
        if (r.scope == QLatin1String("line")) lineSections.insert(r.side + QLatin1Char(':') + r.section);
    }
    QList<ComparisonContribution> styled;
    for (const auto &r : contributions) {
        const auto state = r.state;
        // A fully decided section may contain both accepted and ignored lines.
        // Its aggregate state must not repaint those precise decisions.
        if (r.scope == QLatin1String("section")
            && (state == QLatin1String("accepted") || state == QLatin1String("ignored"))
            && lineSections.contains(r.side + QLatin1Char(':') + r.section))
            continue;
        styled.append(r);
    }
    return styled;
}
namespace {
// Widens the hull under key to hold lines.
template <typename Key> void widen(QMap<Key, PaneMarks::Lines> &hulls, const Key &key, const PaneMarks::Lines &lines)
{
    const auto hull = hulls.find(key);
    if (hull == hulls.end())
        hulls.insert(key, lines);
    else
        *hull = {std::min(hull->first, lines.first), std::max(hull->second, lines.second)};
}
}
PaneMarks::SideStates PaneMarks::sideStates(const QString &side, const QList<ComparisonContribution> &contributions,
                                            const QVariantList &markerBlocks)
{
    SideStates states;
    const auto decide = [](QMap<int, QString> &byLine, int line, const QString &kind) {
        if (!byLine.contains(line) || rank(byLine.value(line)) < rank(kind)) byLine.insert(line, kind);
    };
    // Contributions exist only for sections Git left in conflict, so an undecided one is a conflict.
    for (const auto &region : stylingRegions(contributions)) {
        if (region.side != side) continue;
        const auto kind = region.state == QLatin1String("undecided") ? QStringLiteral("conflict") : region.state;
        const int begin = region.sourceLineBegin, end = region.sourceLineEnd;
        if (begin == end) decide(states.boundaries, begin, kind);
        for (int line = begin; line < end; ++line) decide(states.lines, line, kind);
    }
    QMap<QString, Lines> extents;
    for (const auto &c : contributions)
        if (c.mapped) widen(extents, c.section, {c.resultLineBegin, c.resultLineEnd});
    QList<Lines> blocks;
    for (const auto &value : markerBlocks) {
        const auto block = value.toMap();
        blocks.append({number(block, "resultLineBegin"), number(block, "resultLineEnd")});
    }
    for (const auto &c : contributions) {
        if (c.side != side) continue;
        const int begin = c.sourceLineBegin, end = c.sourceLineEnd;
        if (const auto extent = extents.constFind(c.section); extent != extents.cend()) {
            if (begin == end) widen(states.boundaryExtents, begin, *extent);
            for (int line = begin; line < end; ++line) widen(states.lineExtents, line, *extent);
        }
        if (!c.mapped) continue;
        for (const auto &[first, stop] : blocks)
            if (meets(c.resultLineBegin, c.resultLineEnd, first, stop)) widen(states.blockScopes, first, {begin, end});
    }
    return states;
}
bool PaneMarks::meets(int begin, int end, int first, int stop)
{
    return begin < end ? begin < stop && first < end : begin > first && begin < stop;
}
PaneMarks::ConflictPart PaneMarks::conflictPart(const QVariantMap &passage, const SideStates &states,
                                                const QVariantList &markerBlocks)
{
    const int sb = number(passage, "sourceLineBegin"), se = number(passage, "sourceLineEnd");
    const int rb = number(passage, "resultLineBegin"), re = number(passage, "resultLineEnd");
    ConflictPart part{{}, sb, se, rb, re};
    for (const auto &value : markerBlocks) {
        const auto block = value.toMap();
        const int first = number(block, "resultLineBegin"), stop = number(block, "resultLineEnd");
        if (!meets(rb, re, first, stop)) continue;
        if (rb < re) {
            part.resultBegin = std::max(rb, first);
            part.resultEnd = std::min(re, stop);
        }
        // With no contribution of the side in the block, nothing tells its lines apart.
        if (const auto scope = states.blockScopes.constFind(first); scope != states.blockScopes.cend()) {
            const auto [begin, end] = *scope;
            if (sb < se ? sb >= end || begin >= se : sb < begin || sb > end) return {};
            part.sourceBegin = std::max(sb, begin);
            part.sourceEnd = std::max(part.sourceBegin, std::min(se, end));
        }
        part.kind = QStringLiteral("conflict");
        return part;
    }
    const bool empty = sb == se;
    const auto &byLine = empty ? states.boundaries : states.lines;
    const auto &extents = empty ? states.boundaryExtents : states.lineExtents;
    int held = -1, last = -1;
    std::optional<Lines> extent;
    for (int line = sb; line < std::max(se, sb + 1); ++line) {
        const auto state = byLine.constFind(line);
        if (state == byLine.cend() || rank(*state) == 0) continue;
        if (rank(*state) > rank(part.kind)) part.kind = *state;
        held = held < 0 ? line : held;
        last = line;
        if (const auto lines = extents.constFind(line); lines != extents.cend())
            extent =
                extent ? Lines{std::min(extent->first, lines->first), std::max(extent->second, lines->second)} : *lines;
    }
    if (part.kind.isEmpty()) return part;
    if (!empty) {
        part.sourceBegin = held;
        part.sourceEnd = last + 1;
    }
    // An empty result end stays on its gap; a result range that misses the conflict's lines stays whole.
    if (extent && rb < re && std::max(rb, extent->first) < std::min(re, extent->second)) {
        part.resultBegin = std::max(rb, extent->first);
        part.resultEnd = std::min(re, extent->second);
    }
    return part;
}
namespace {
struct MarkedLines {
    MarkedLines(const QString &selected, const QList<ComparisonContribution> &contributions,
                const QVariantList &markerBlocks)
        : pane(selected), result(selected == QLatin1String("result")), blocks(markerBlocks)
    {
        for (const auto &side : {QStringLiteral("stage2"), QStringLiteral("stage3")})
            if (result || side == pane) sides.insert(side, PaneMarks::sideStates(side, contributions, blocks));
    }
    void mark(int first, int end, const QString &kind)
    {
        for (int line = first; line < end; ++line) {
            const auto key = QString::number(line);
            if (!lines.contains(key) || PaneMarks::rank(lines.value(key).toString()) < PaneMarks::rank(kind))
                lines.insert(key, kind);
        }
    }
    // Passages put no mark on a line. In the result, an equal passage records which
    // sources a line matches, for inspection. Where the part of a passage that carries a
    // conflict is empty in this pane, it leaves a gap: the empty end of its connector band.
    void passage(const QVariantMap &p)
    {
        const auto side = string(p, "side");
        const auto states = sides.constFind(side);
        if (states == sides.cend()) return;
        if (string(p, "kind") == QLatin1String("equal")) {
            if (result)
                for (int line = number(p, "resultLineBegin"); line < number(p, "resultLineEnd"); ++line)
                    from[line] |= side == QLatin1String("stage2") ? 1U : 2U;
            return;
        }
        const auto part = PaneMarks::conflictPart(p, *states, blocks);
        const int begin = result ? part.resultBegin : part.sourceBegin;
        if (!part.kind.isEmpty() && begin == (result ? part.resultEnd : part.sourceEnd))
            gaps.insert(QString::number(begin), true);
    }
    // Every contribution belongs to a section Git left in conflict, so an
    // undecided one needs a decision. Git's merged ranges have none, so they
    // carry no mark.
    void contribution(const ComparisonContribution &r)
    {
        const auto state = r.state;
        if (result && r.mapped) {
            const int first = r.resultLineBegin, end = r.resultLineEnd;
            if (state == QLatin1String("undecided"))
                mark(first, end, QStringLiteral("conflict"));
            else if (state == QLatin1String("manual"))
                mark(first, end, QStringLiteral("manual"));
            else if (state == QLatin1String("accepted"))
                mark(first, end, QStringLiteral("accepted"));
            if (r.handEdited)
                for (int line = first; line < end; ++line) from[line] = 4U;
        } else if (!result && r.side == pane && state != QLatin1String("manual")) {
            mark(r.sourceLineBegin, r.sourceLineEnd,
                 state == QLatin1String("undecided") ? QStringLiteral("conflict") : state);
        }
    }
    void resultMarks(const QVariantList &edited, const QVariantList &blocks, const QVariantList &orphans)
    {
        for (const auto &value : edited) {
            const auto e = value.toMap();
            const int first = number(e, "resultLineBegin"), end = std::max(number(e, "resultLineEnd"), first + 1);
            mark(first, end, QStringLiteral("manual"));
            for (int line = first; line < end; ++line) from[line] = 4U;
        }
        for (const auto &value : blocks) {
            const auto b = value.toMap();
            mark(number(b, "resultLineBegin"), number(b, "resultLineEnd"), QStringLiteral("markers"));
        }
        for (const auto &value : orphans) {
            const int line = number(value.toMap(), "line");
            mark(line, line + 1, QStringLiteral("markers"));
        }
    }
    QVariantMap data() const
    {
        QVariantMap letters;
        for (auto it = from.cbegin(); it != from.cend(); ++it) {
            const char *const glyph[] = {"", "L", "R", "B", "m"};
            letters.insert(QString::number(it.key()), QString::fromLatin1(glyph[it.value()]));
        }
        return {{QStringLiteral("lines"), lines}, {QStringLiteral("gaps"), gaps}, {QStringLiteral("letters"), letters}};
    }
    const QString &pane;
    bool result;
    const QVariantList &blocks;
    // The contribution states of each source side whose passages this pane reads.
    QMap<QString, PaneMarks::SideStates> sides;
    QVariantMap lines, gaps;
    QMap<int, unsigned> from;
};
}
QVariantMap PaneMarks::marks(const QString &pane, const QVariantList &passages,
                             const QList<ComparisonContribution> &contributions, const QVariantList &edited,
                             const QVariantList &blocks, const QVariantList &orphans) const
{
    MarkedLines projection(pane, contributions, blocks);
    for (const auto &value : passages) projection.passage(value.toMap());
    for (const auto &region : stylingRegions(contributions)) projection.contribution(region);
    if (projection.result) projection.resultMarks(edited, blocks, orphans);
    return projection.data();
}
QVariantMap PaneMarks::folds(const QVariantList &blocks, bool shown) const
{
    QVariantList hidden;
    QVariantMap rows;
    if (!shown)
        for (const auto &value : blocks) {
            const auto block = value.toMap();
            const auto lines = block.value(QStringLiteral("markerLines")).toList();
            if (!block.value(QStringLiteral("folded")).toBool() || lines.size() < 2) continue;
            const auto first = lines.first().toMap(), last = lines.last().toMap();
            hidden.append(QVariantMap{{QStringLiteral("line"), first.value(QStringLiteral("line"))},
                                      {QStringLiteral("text"), first.value(QStringLiteral("text"))},
                                      {QStringLiteral("last"), last.value(QStringLiteral("line"))},
                                      {QStringLiteral("lastText"), last.value(QStringLiteral("text"))}});
            rows.insert(QString::number(number(first, "line")),
                        QVariantMap{{QStringLiteral("last"), last.value(QStringLiteral("line"))},
                                    {QStringLiteral("sections"), block.value(QStringLiteral("sections"))}});
        }
    std::sort(hidden.begin(), hidden.end(), [](const QVariant &a, const QVariant &b) {
        return number(a.toMap(), "line") < number(b.toMap(), "line");
    });
    return {{QStringLiteral("hidden"), hidden}, {QStringLiteral("rows"), rows}};
}
QVariantList PaneMarks::current(const QString &pane, const QVariant &targetValue, const QString &fileId,
                                const QVariantList &passages, const QList<ComparisonContribution> &contributions,
                                TextBlocks *blocks) const
{
    QVariantList ranges;
    const auto target = targetValue.metaType() == QMetaType::fromType<QJSValue>()
        ? targetValue.value<QJSValue>().toVariant().toMap()
        : targetValue.toMap();
    if (target.isEmpty() || (presentation_ && !presentation_->accepts(target))) return ranges;
    const auto scope = string(target, "scope");
    if (scope == QLatin1String("decoration")) {
        if (pane == string(target, "side"))
            return {QVariant::fromValue(range(number(target, "sourceBegin"), number(target, "sourceEnd")))};
        if (pane == QLatin1String("result"))
            return number(target, "resultBegin") > 0
                ? QVariantList{QVariant::fromValue(range(number(target, "resultBegin"), number(target, "resultEnd")))}
                : ranges;
    } else if (string(target, "fileId") != fileId || number(target, "count") <= 0)
        return ranges;
    int first = scope == QLatin1String("decoration") ? number(target, "resultBegin") : -1;
    int end = scope == QLatin1String("decoration") ? number(target, "resultEnd") : -1;
    if (scope == QLatin1String("result") && number(target, "utf16Begin") >= 0 && blocks) {
        const int begin = number(target, "utf16Begin"), stop = number(target, "utf16End");
        first = blocks->lineAt(begin);
        end = stop > begin ? blocks->lineAt(stop - 1) + 1 : first;
    }
    if (pane == QLatin1String("result")) {
        if (first > 0) ranges.append(QVariant::fromValue(range(first, end)));
        return ranges;
    }
    for (const auto &r : contributions) {
        if (r.id == string(target, "contributionId") && r.side == pane) {
            ranges.append(QVariant::fromValue(range(r.sourceLineBegin, r.sourceLineEnd)));
            return ranges;
        }
    }
    if (first <= 0) return ranges;
    for (const auto &value : passages) {
        const auto p = value.toMap();
        if (string(p, "side") != pane) continue;
        const int begin = number(p, "resultLineBegin"), stop = number(p, "resultLineEnd");
        const bool meets =
            stop > begin ? begin < std::max(end, first + 1) && first < stop : begin >= first && begin <= end;
        if (!meets) continue;
        const int source = number(p, "sourceLineBegin");
        ranges.append(QVariant::fromValue(
            string(p, "kind") == QLatin1String("equal")
                ? range(source + std::max(first, begin) - begin, source + std::min(end, stop) - begin)
                : range(source, number(p, "sourceLineEnd"))));
    }
    return ranges;
}
bool PaneMarks::contains(const QVariantList &ranges, int line) const
{
    for (const auto &value : ranges) {
        const auto r = value.toList();
        if (r.size() >= 2 && line >= r[0].toInt() && line < r[1].toInt()) return true;
    }
    return false;
}
bool PaneMarks::gap(const QVariantList &ranges, int line) const
{
    for (const auto &value : ranges) {
        const auto r = value.toList();
        if (r.size() >= 2 && r[0].toInt() == line && r[1].toInt() == line) return true;
    }
    return false;
}
bool PaneMarks::overlaps(const QVariantList &ranges, int first, int last) const
{
    for (const auto &value : ranges) {
        const auto r = value.toList();
        if (r.size() >= 2 && r[0].toInt() <= last && first < std::max(r[1].toInt(), r[0].toInt() + 1)) return true;
    }
    return false;
}
}
