#ifndef DOUBLE_PAGE_SPREAD_H
#define DOUBLE_PAGE_SPREAD_H

#include <QRect>
#include <QRectF>
#include <QSize>
#include <Qt>

#include <functional>

// Geometry of the image composed for a double page view.
//
// Both pages get the same height (the same width when they are stacked, after a 90 or 270 degrees rotation).
// With a centered seam, the seam between the pages is at the center of the image whatever the shapes of the
// pages, so it stays at the same place on screen when the user turns pages: the narrower page is aligned to
// the seam and the space at its outer side is left empty. A gap separates the pages, centered on the seam.
struct DoublePageSpread {
    QSize size;
    // the pages of the view in reading order: the page of the current index and the next one
    QRect firstPageRect;
    QRect secondPageRect;
    // Qt::Vertical: the pages are side by side, Qt::Horizontal: they are stacked
    Qt::Orientation seamOrientation = Qt::Vertical;
    // space between the pages along the axis that crosses the seam, in pixels of the composed image
    int gap = 0;

    bool isValid() const { return !size.isEmpty(); }
    // true if the pages fill the whole image, nothing has to be left transparent
    bool coversImage() const;
    // the size of the image with the same pages and no gap
    QSize sizeWithoutGap() const;
    // `rect` in units of `size`, [0, 1] in both axes
    QRectF normalizedRect(const QRect &rect) const;
};

// `firstPageSize` and `secondPageSize` are the sizes of the pages as rendered (rotation already applied).
// `rotation` is 0, 90, 180 or 270, anything else gives an invalid spread. Manga mode puts the first page on the
// right. Without `centerSeam`, the pages are packed one after the other.
DoublePageSpread layoutDoublePageSpread(const QSize &firstPageSize, const QSize &secondPageSize, int rotation, bool manga, int gap, bool centerSeam);

// The gap, in pixels of the composed image, that is `screenGap` pixels on screen once the spread is scaled to the
// screen. `spreadSize` is the size of the composed image without any gap. `fitToScreen` gives the on-screen size
// of an image size, and the scale it applies can depend on the gap (fit to width). The gap is capped to a quarter
// of the viewport length along the axis that crosses the seam.
int doublePageImageGap(const QSize &spreadSize, Qt::Orientation seamOrientation, int screenGap,
                       const QSize &viewportSize, const std::function<QSize(const QSize &)> &fitToScreen);

#endif // DOUBLE_PAGE_SPREAD_H
