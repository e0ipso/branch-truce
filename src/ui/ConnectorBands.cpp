// Computes connector passages and their visible geometry for a pair of panes.
#include "ConnectorBands.h"
#include <QMap>
#include <QPainterPath>
#include <algorithm>

namespace branch_truce {
namespace {
int number(const QVariantMap &m, const char *key) { return m.value(QLatin1String(key)).toInt(); }
QString string(const QVariantMap &m, const char *key) { return m.value(QLatin1String(key)).toString(); }
}
ConnectorBands::ConnectorBands(QObject *parent) : QObject(parent) {}
void ConnectorBands::setSourceBlocks(TextBlocks *blocks)
{
    if (sourceBlocks_ == blocks) return;
    disconnect(sourceConnection_);
    sourceBlocks_ = blocks;
    if (blocks)
        sourceConnection_ =
            connect(blocks, &TextBlocks::layoutChanged, this, &ConnectorBands::update, Qt::QueuedConnection);
    update();
    Q_EMIT inputsChanged();
}
void ConnectorBands::setResultBlocks(TextBlocks *blocks)
{
    if (resultBlocks_ == blocks) return;
    disconnect(resultConnection_);
    resultBlocks_ = blocks;
    if (blocks)
        resultConnection_ =
            connect(blocks, &TextBlocks::layoutChanged, this, &ConnectorBands::update, Qt::QueuedConnection);
    update();
    Q_EMIT inputsChanged();
}
QVariantMap ConnectorBands::bandForLine(int line, bool result) const { return bandOnLine(line, result, true); }
QVariantMap ConnectorBands::bandHolding(int line, bool result) const { return bandOnLine(line, result, false); }
QVariantMap ConnectorBands::bandOnLine(int line, bool result, bool emptyRanges) const
{
    for (const auto &value : bands_) {
        const auto band = value.toMap();
        const int begin = number(band, result ? "resultBegin" : "sourceBegin");
        const int end = number(band, result ? "resultEnd" : "sourceEnd");
        if (begin == end && !emptyRanges) continue;
        if (line >= begin && line < std::max(begin + 1, end)) return band;
    }
    return {};
}
QVariantMap ConnectorBands::bandAt(qreal x, qreal y, qreal width, bool leftSide) const
{
    if (width <= 0 || x < 0 || x > width) return {};
    const qreal sourceX = leftSide ? x : width - x;
    y -= sourceParentY_;
    if (y < 0 || y > viewportHeight_) return {};
    for (const auto &value : visibleBands_) {
        const auto band = value.toMap();
        const qreal sourceTop = band.value(QStringLiteral("sourceTop")).toReal();
        const qreal sourceBottom = band.value(QStringLiteral("sourceBottom")).toReal();
        const qreal resultTop = band.value(QStringLiteral("resultTop")).toReal();
        const qreal resultBottom = band.value(QStringLiteral("resultBottom")).toReal();
        // Keep the attachment edges inclusive, as with the former straight bands.
        if ((sourceX == 0 && y >= sourceTop && y <= sourceBottom)
            || (sourceX == width && y >= resultTop && y <= resultBottom))
            return band;
        // Match ConnectorHandle's cubic edges in source-to-result coordinates.
        // Clipping happens after constructing the full, scrolled passage bounds.
        QPainterPath ribbon;
        ribbon.moveTo(0, sourceTop);
        ribbon.cubicTo(width / 2, sourceTop, width / 2, resultTop, width, resultTop);
        ribbon.lineTo(width, resultBottom);
        ribbon.cubicTo(width / 2, resultBottom, width / 2, sourceBottom, 0, sourceBottom);
        ribbon.closeSubpath();
        if (ribbon.contains(QPointF(sourceX, y))) return band;
    }
    return {};
}
QVariantList ConnectorBands::projectPassages(const QMap<int, QString> &lines) const
{
    QVariantList projected;
    for (const auto &value : passages_) {
        const auto passage = value.toMap();
        if (string(passage, "side") != side_) continue;
        const int sb = number(passage, "sourceLineBegin"), se = number(passage, "sourceLineEnd");
        const int rb = number(passage, "resultLineBegin"), re = number(passage, "resultLineEnd");
        const auto kind = string(passage, "kind");
        if (kind != QLatin1String("equal") || sb >= se || se - sb != re - rb) {
            projected.append(value);
            continue;
        }
        // Equal correspondence is exact line by line. Split it at decision
        // boundaries so accepting one line never tints its equal neighbours.
        const auto kindAt = [&](int line) { return lines.value(line, kind); };
        for (int first = sb; first < se;) {
            const auto state = kindAt(first);
            int stop = first + 1;
            while (stop < se && kindAt(stop) == state) ++stop;
            auto part = passage;
            part[QStringLiteral("kind")] = state;
            part[QStringLiteral("sourceLineBegin")] = first;
            part[QStringLiteral("sourceLineEnd")] = stop;
            part[QStringLiteral("resultLineBegin")] = rb + first - sb;
            part[QStringLiteral("resultLineEnd")] = rb + stop - sb;
            projected.append(part);
            first = stop;
        }
    }
    return projected;
}

void ConnectorBands::appendBand(const QVariantMap &passage, const QVariantMap &rows,
                                const PaneMarks::SideStates &states, QVariantList &all, QMap<int, int> &folded) const
{
    if (string(passage, "side") != side_) return;
    const bool equal = string(passage, "kind") == QLatin1String("equal");
    const int rb = number(passage, "resultLineBegin"), re = number(passage, "resultLineEnd");
    int row = 0, stop = 0;
    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
        const int first = it.key().toInt(), last = number(it.value().toMap(), "last") + 1;
        if (PaneMarks::meets(rb, re, first, last)) {
            row = first;
            stop = last;
            break;
        }
    }
    const bool inRow = row > 0 && (!equal || (rb > row && re <= stop));
    if (!inRow && equal) return;
    // A range Git merged cleanly carries no conflict, so it gets no band. The part leaves out
    // the clean lines that the passage holds beside its conflict.
    const auto part = PaneMarks::conflictPart(passage, states, markerBlocks_);
    if (part.kind.isEmpty()) return;
    if (!inRow) {
        all.append(QVariantMap{{"kind", part.kind},
                               {"sourceBegin", part.sourceBegin},
                               {"sourceEnd", part.sourceEnd},
                               {"resultBegin", part.resultBegin},
                               {"resultEnd", part.resultEnd}});
        return;
    }
    // The passages in a folded block share one band, which ends on the block's one row.
    if (folded.contains(row)) {
        const int i = folded.value(row);
        auto band = all.at(i).toMap();
        band[QStringLiteral("sourceBegin")] = std::min(number(band, "sourceBegin"), part.sourceBegin);
        band[QStringLiteral("sourceEnd")] = std::max(number(band, "sourceEnd"), part.sourceEnd);
        all[i] = band;
        return;
    }
    folded[row] = static_cast<int>(all.size());
    all.append(QVariantMap{{"kind", "conflict"},
                           {"sourceBegin", part.sourceBegin},
                           {"sourceEnd", part.sourceEnd},
                           {"resultBegin", row},
                           {"resultEnd", stop}});
}

QVariantList ConnectorBands::projectBands() const
{
    // Only the passages of Git's conflicts get bands. Git's merged ranges have no contribution.
    const auto states = PaneMarks::sideStates(side_, contributions_, markerBlocks_);
    const auto rows = fold_.value(QStringLiteral("rows")).toMap();
    QMap<int, int> folded;
    QVariantList all;
    for (const auto &value : projectPassages(states.lines)) appendBand(value.toMap(), rows, states, all, folded);
    return all;
}

qreal ConnectorBands::bandEdge(bool source, int begin, int end, bool bottom) const
{
    const auto *blocks = source ? sourceBlocks_.data() : resultBlocks_.data();
    const qreal parent = source ? 0 : resultParentY_ - sourceParentY_;
    const qreal offset =
        source ? sourceEditorY_ + sourcePadding_ - sourceScroll_ : resultEditorY_ + resultPadding_ - resultScroll_;
    // Half-open endpoints use the laid-out block boundaries, including
    // wrapped rows and the single visible row of a folded marker block.
    return parent + offset + blocks->yAtLine(bottom ? end : begin) + (begin < end ? 0 : (bottom ? rule_ : -rule_) / 2);
}

qsizetype ConnectorBands::shownIndex(const QVariantList &all, bool below) const
{
    const qreal extent = below ? viewportHeight_ : 0;
    const qreal sourceLine = sourceBlocks_->lineAtY(sourceScroll_ + extent - sourceEditorY_ - sourcePadding_);
    const qreal resultLine = resultBlocks_->lineAtY(resultScroll_ + extent - resultEditorY_ - resultPadding_
                                                    - resultParentY_ + sourceParentY_);
    qsizetype low = 0, high = all.size();
    while (low < high) {
        const qsizetype middle = low + (high - low) / 2;
        const auto band = all.at(middle).toMap();
        const bool found = below ? number(band, "sourceBegin") > sourceLine && number(band, "resultBegin") > resultLine
                                 : number(band, "sourceEnd") >= sourceLine || number(band, "resultEnd") >= resultLine;
        if (found)
            high = middle;
        else
            low = middle + 1;
    }
    return low;
}

bool ConnectorBands::currentBand(int begin, int end) const
{
    for (const auto &rangeValue : current_) {
        const auto range = rangeValue.toList();
        if (range.size() >= 2 && begin < std::max(range[1].toInt(), range[0].toInt() + 1)
            && range[0].toInt() < std::max(end, begin + 1)) {
            return true;
        }
    }
    return false;
}

QVariantList ConnectorBands::collectVisibleBands(const QVariantList &all) const
{
    QVariantList visible;
    if (sourceBlocks_ && resultBlocks_ && viewportHeight_ > 0) {
        const qsizetype first = shownIndex(all, false), last = shownIndex(all, true);
        for (qsizetype i = first; i < last; ++i) {
            auto band = all.at(i).toMap();
            const int sb = number(band, "sourceBegin"), se = number(band, "sourceEnd");
            const int rb = number(band, "resultBegin"), re = number(band, "resultEnd");
            const qreal st = bandEdge(true, sb, se, false), sl = bandEdge(true, sb, se, true);
            const qreal rt = bandEdge(false, rb, re, false), rl = bandEdge(false, rb, re, true);
            if (std::max(sl, rl) < 0 || std::min(st, rt) > viewportHeight_) continue;
            const bool current = currentBand(sb, se);
            band.insert(QStringLiteral("current"), current);
            band.insert(QStringLiteral("sourceTop"), st);
            band.insert(QStringLiteral("sourceBottom"), sl);
            band.insert(QStringLiteral("resultTop"), rt);
            band.insert(QStringLiteral("resultBottom"), rl);
            visible.append(band);
        }
    }
    return visible;
}

void ConnectorBands::update()
{
    const auto all = projectionDirty_ ? projectBands() : bands_;
    projectionDirty_ = false;
    const auto visible = collectVisibleBands(all);
    if (bands_ == all && visibleBands_ == visible) return;
    bands_ = all;
    visibleBands_ = visible;
    Q_EMIT changed();
}
}
