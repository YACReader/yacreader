#include "comic_page_label.h"

#include "book_fold_shadow.h"

#include <QPaintEvent>
#include <QPainter>

ComicPageLabel::ComicPageLabel(QWidget *parent)
    : QLabel(parent)
{
}

void ComicPageLabel::setBookFoldShadow(bool enabled, const DoublePageSpread &spread)
{
    foldShadowEnabled = enabled;
    foldSpread = spread;
    update();
}

void ComicPageLabel::paintEvent(QPaintEvent *event)
{
    QLabel::paintEvent(event);
    if (!foldShadowEnabled || !foldSpread.isValid() || pixmap().isNull()) {
        return;
    }

    QPainter painter(this);
    painter.setClipRegion(event->region());
    drawBookFoldShadow(painter, contentsRect(), foldSpread);
}
