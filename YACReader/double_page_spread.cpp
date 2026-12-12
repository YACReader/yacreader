#include "double_page_spread.h"

#include <QtGlobal>

bool DoublePageSpread::coversImage() const
{
    if (!isValid()) {
        return false;
    }
    // the page rects are disjoint and inside the image
    const auto area = [](const QSize &s) { return qint64(s.width()) * s.height(); };
    return area(firstPageRect.size()) + area(secondPageRect.size()) == area(size);
}

QSize DoublePageSpread::sizeWithoutGap() const
{
    if (!isValid()) {
        return { };
    }
    return seamOrientation == Qt::Vertical ? QSize(size.width() - gap, size.height())
                                           : QSize(size.width(), size.height() - gap);
}

QRectF DoublePageSpread::normalizedRect(const QRect &rect) const
{
    if (!isValid()) {
        return { };
    }
    const qreal width = size.width();
    const qreal height = size.height();
    return QRectF(rect.x() / width, rect.y() / height, rect.width() / width, rect.height() / height);
}

DoublePageSpread layoutDoublePageSpread(const QSize &firstPageSize, const QSize &secondPageSize, int rotation, bool manga, int gap, bool centerSeam)
{
    if (firstPageSize.isEmpty() || secondPageSize.isEmpty()) {
        return { };
    }
    if (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270) {
        return { };
    }

    const bool sideBySide = rotation == 0 || rotation == 180;
    // The first page in reading order is at the left (top when stacked). Manga mode and the rotations that turn
    // the spread upside down reverse that order.
    const bool firstPageAtStart = (rotation == 0 || rotation == 90) != manga;

    QSize start = firstPageAtStart ? firstPageSize : secondPageSize;
    QSize end = firstPageAtStart ? secondPageSize : firstPageSize;

    // both pages get the length of the longest one across the seam
    int crossLength;
    if (sideBySide) {
        crossLength = qMax(start.height(), end.height());
        start = start.scaled(start.width(), crossLength, Qt::KeepAspectRatioByExpanding);
        end = end.scaled(end.width(), crossLength, Qt::KeepAspectRatioByExpanding);
    } else {
        crossLength = qMax(start.width(), end.width());
        start = start.scaled(crossLength, start.height(), Qt::KeepAspectRatioByExpanding);
        end = end.scaled(crossLength, end.height(), Qt::KeepAspectRatioByExpanding);
    }

    const int startLength = sideBySide ? start.width() : start.height();
    const int endLength = sideBySide ? end.width() : end.height();
    const int halfLength = qMax(startLength, endLength);
    const int startSlot = centerSeam ? halfLength : startLength;
    const int endSlot = centerSeam ? halfLength : endLength;

    DoublePageSpread spread;
    spread.gap = qMax(0, gap);
    spread.seamOrientation = sideBySide ? Qt::Vertical : Qt::Horizontal;

    const int length = startSlot + spread.gap + endSlot;
    QRect startRect;
    QRect endRect;
    if (sideBySide) {
        spread.size = QSize(length, crossLength);
        startRect = QRect(QPoint(startSlot - startLength, 0), start);
        endRect = QRect(QPoint(startSlot + spread.gap, 0), end);
    } else {
        spread.size = QSize(crossLength, length);
        startRect = QRect(QPoint(0, startSlot - startLength), start);
        endRect = QRect(QPoint(0, startSlot + spread.gap), end);
    }

    spread.firstPageRect = firstPageAtStart ? startRect : endRect;
    spread.secondPageRect = firstPageAtStart ? endRect : startRect;
    return spread;
}

int doublePageImageGap(const QSize &spreadSize, Qt::Orientation seamOrientation, int screenGap,
                       const QSize &viewportSize, const std::function<QSize(const QSize &)> &fitToScreen)
{
    if (screenGap <= 0 || spreadSize.isEmpty() || !fitToScreen) {
        return 0;
    }

    const bool sideBySide = seamOrientation == Qt::Vertical;
    const int viewportLength = sideBySide ? viewportSize.width() : viewportSize.height();
    // a wider gap would leave little room for the pages
    screenGap = qMin(screenGap, viewportLength / 4);
    if (screenGap <= 0) {
        return 0;
    }

    // The scale can depend on the gap (fit to width) and the gap depends on the scale. Each round divides the
    // error by viewportLength / screenGap (>= 4), a few rounds are enough for a sub-pixel result.
    qreal gap = 0;
    for (int round = 0; round < 4; ++round) {
        const int imageGap = qRound(gap);
        const QSize imageSize = sideBySide ? QSize(spreadSize.width() + imageGap, spreadSize.height())
                                           : QSize(spreadSize.width(), spreadSize.height() + imageGap);
        const QSize screenSize = fitToScreen(imageSize);
        // the length across the seam does not include the gap
        const qreal scale = sideBySide ? qreal(screenSize.height()) / imageSize.height()
                                       : qreal(screenSize.width()) / imageSize.width();
        if (scale <= 0) {
            return 0;
        }
        gap = screenGap / scale;
    }
    return qRound(gap);
}
