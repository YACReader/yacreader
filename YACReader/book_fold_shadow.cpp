#include "book_fold_shadow.h"

#include "double_page_spread.h"

#include <QLinearGradient>
#include <QPainter>

namespace {

QRectF mapToSpreadRect(const QRectF &normalized, const QRectF &spreadRect)
{
    return QRectF(spreadRect.left() + normalized.left() * spreadRect.width(),
                  spreadRect.top() + normalized.top() * spreadRect.height(),
                  normalized.width() * spreadRect.width(),
                  normalized.height() * spreadRect.height());
}

// The fold shadow centered on `seamPosition`, limited to `pageRect`: a page at the start of the spread gets the
// first half of the gradient, a page at the end gets the second half.
void drawFoldShadowOnPage(QPainter &painter, const QRectF &pageRect, qreal seamPosition, qreal radius, bool verticalSeam)
{
    const QRectF shadowRect = (verticalSeam
                                       ? QRectF(seamPosition - radius, pageRect.top(), radius * 2, pageRect.height())
                                       : QRectF(pageRect.left(), seamPosition - radius, pageRect.width(), radius * 2))
                                      .intersected(pageRect);
    if (shadowRect.isEmpty()) {
        return;
    }
    // Skip gradient setup when the exposed viewport or magnifier misses the fold.
    if (painter.hasClipping() && !painter.clipBoundingRect().intersects(shadowRect)) {
        return;
    }

    QLinearGradient gradient;
    if (verticalSeam) {
        gradient = QLinearGradient(seamPosition - radius, 0, seamPosition + radius, 0);
    } else {
        gradient = QLinearGradient(0, seamPosition - radius, 0, seamPosition + radius);
    }
    gradient.setColorAt(0.0, QColor(0, 0, 0, 0));
    gradient.setColorAt(0.32, QColor(0, 0, 0, 8));
    gradient.setColorAt(0.42, QColor(0, 0, 0, 35));
    gradient.setColorAt(0.48, QColor(0, 0, 0, 90));
    gradient.setColorAt(0.5, QColor(0, 0, 0, 125));
    gradient.setColorAt(0.54, QColor(0, 0, 0, 72));
    gradient.setColorAt(0.68, QColor(0, 0, 0, 18));
    gradient.setColorAt(1.0, QColor(0, 0, 0, 0));

    painter.fillRect(shadowRect, gradient);
}

} // namespace

void drawBookFoldShadow(QPainter &painter, const QRectF &spreadRect, const DoublePageSpread &spread)
{
    if (!spread.isValid() || spreadRect.isEmpty()) {
        return;
    }

    const bool verticalSeam = spread.seamOrientation == Qt::Vertical;
    const QRectF firstPage = mapToSpreadRect(spread.normalizedRect(spread.firstPageRect), spreadRect);
    const QRectF secondPage = mapToSpreadRect(spread.normalizedRect(spread.secondPageRect), spreadRect);
    const bool firstPageAtStart = verticalSeam ? firstPage.left() <= secondPage.left() : firstPage.top() <= secondPage.top();
    const QRectF &startPage = firstPageAtStart ? firstPage : secondPage;
    const QRectF &endPage = firstPageAtStart ? secondPage : firstPage;

    const qreal startLength = verticalSeam ? startPage.width() : startPage.height();
    const qreal endLength = verticalSeam ? endPage.width() : endPage.height();
    const qreal radius = qMin(qreal(36), qMin(startLength, endLength));
    if (radius <= 0) {
        return;
    }

    // the inner edges of the pages, they are the same edge when there is no gap
    const qreal startEdge = verticalSeam ? startPage.right() : startPage.bottom();
    const qreal endEdge = verticalSeam ? endPage.left() : endPage.top();

    painter.save();
    drawFoldShadowOnPage(painter, startPage, startEdge, radius, verticalSeam);
    drawFoldShadowOnPage(painter, endPage, endEdge, radius, verticalSeam);
    if (spread.gap == 0) {
        const QRectF creaseRect = verticalSeam
                ? QRectF(startEdge - 0.5, spreadRect.top(), 1, spreadRect.height())
                : QRectF(spreadRect.left(), startEdge - 0.5, spreadRect.width(), 1);
        painter.fillRect(creaseRect.intersected(startPage.united(endPage)), QColor(0, 0, 0, 145));
    }
    painter.restore();
}
