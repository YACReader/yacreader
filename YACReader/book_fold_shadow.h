#ifndef BOOK_FOLD_SHADOW_H
#define BOOK_FOLD_SHADOW_H

#include <QRectF>

class QPainter;
struct DoublePageSpread;

// `spreadRect` is where the image composed for `spread` is drawn, in displayed page units. The painter may
// transform them into a magnifier crop, keeping the same fold geometry in both views.
//
// Each page gets its half of the shadow along its inner edge, so the shadow follows the pages when a gap
// separates them. Nothing is painted outside the pages (the gap shows the background of the viewer) and the
// crease is only drawn where the pages touch.
void drawBookFoldShadow(QPainter &painter, const QRectF &spreadRect, const DoublePageSpread &spread);

#endif
