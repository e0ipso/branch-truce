// Computes comparison pane line marks, folds and navigation ranges.
#pragma once
#include "TextBlocks.h"
#include "app/ComparisonPresentation.h"
#include <QMap>
#include <QObject>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>
#include <utility>

namespace branch_truce {
class PaneMarks : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(branch_truce::ComparisonPresentation *presentation READ presentation WRITE setPresentation NOTIFY
                   presentationChanged)
    Q_PROPERTY(bool markersShown READ markersShown WRITE setMarkersShown NOTIFY markersShownChanged)
#define MARKS_PROPERTY(name) Q_PROPERTY(QVariantMap name READ name NOTIFY name##Changed)
    MARKS_PROPERTY(lineMarks)
    MARKS_PROPERTY(fold)
    MARKS_PROPERTY(sections)
#undef MARKS_PROPERTY
public:
    explicit PaneMarks(QObject *parent = nullptr) : QObject(parent) { refresh(); }
    ComparisonPresentation *presentation() const { return presentation_; }
    void setPresentation(ComparisonPresentation *comparison);
    bool markersShown() const { return markersShown_; }
    void setMarkersShown(bool shown);
#define MARKS_READ(name)                                                                                               \
    QVariantMap name() const { return name##_; }
    MARKS_READ(lineMarks)
    MARKS_READ(fold)
    MARKS_READ(sections)
#undef MARKS_READ
    static int rank(const QString &kind);
    static QList<ComparisonContribution> stylingRegions(const QList<ComparisonContribution> &contributions);
    // A half-open line range [begin, end).
    using Lines = std::pair<int, int>;
    // What the contributions of one side give its source lines, for its marks, gaps and bands.
    struct SideStates {
        // The state of each source line. An empty range gives its state to its boundary line.
        QMap<int, QString> lines, boundaries;
        // The result lines of the conflict that holds each source line or boundary: the hull
        // of the mapped result lines of its section on both sides.
        QMap<int, Lines> lineExtents, boundaryExtents;
        // The hull of the source lines of the side's contributions that map into each marker
        // block, by the block's first result line.
        QMap<int, Lines> blockScopes;
    };
    static SideStates sideStates(const QString &side, const QList<ComparisonContribution> &contributions,
                                 const QVariantList &markerBlocks);
    // Whether result lines [begin, end) meet the lines [first, stop). An empty range
    // meets them only strictly inside.
    static bool meets(int begin, int end, int first, int stop);
    // The part of a passage of one side that its connector band joins, and the band's kind.
    // Each empty end of the part is a gap in its pane. An empty kind means that the passage
    // holds no conflict, because Git merged it cleanly.
    struct ConflictPart {
        QString kind;
        int sourceBegin = 0, sourceEnd = 0, resultBegin = 0, resultEnd = 0;
    };
    // A passage that meets a marker block is a conflict. Its part keeps the block's result
    // lines and the side's source lines that map into the block. When all its source lines
    // are outside those, its kind is empty. Another passage takes the highest-ranked state
    // on its source lines, or on its boundary when its source range is empty. Its part keeps
    // the source lines that have a state and the result lines of their conflict.
    static ConflictPart conflictPart(const QVariantMap &passage, const SideStates &states,
                                     const QVariantList &markerBlocks);
    Q_INVOKABLE QVariantMap marks(const QString &pane, const QVariantList &passages,
                                  const QList<ComparisonContribution> &contributions, const QVariantList &edited,
                                  const QVariantList &blocks, const QVariantList &orphans) const;
    Q_INVOKABLE QVariantMap folds(const QVariantList &blocks, bool shown) const;
    Q_INVOKABLE QVariantList current(const QString &pane, const QVariant &target, const QString &fileId,
                                     const QVariantList &passages, const QList<ComparisonContribution> &contributions,
                                     TextBlocks *blocks) const;
Q_SIGNALS:
    void presentationChanged();
    void markersShownChanged();
#define MARKS_SIGNAL(name) void name##Changed();
    MARKS_SIGNAL(lineMarks)
    MARKS_SIGNAL(fold)
    MARKS_SIGNAL(sections)
#undef MARKS_SIGNAL
public:
    Q_INVOKABLE bool contains(const QVariantList &ranges, int line) const;
    Q_INVOKABLE bool gap(const QVariantList &ranges, int line) const;
    Q_INVOKABLE bool overlaps(const QVariantList &ranges, int first, int last) const;

private:
    void refresh();
    QPointer<ComparisonPresentation> presentation_;
    QMetaObject::Connection presentationConnection_;
    bool markersShown_ = false;
    QVariantMap lineMarks_, fold_, sections_;
};
}
