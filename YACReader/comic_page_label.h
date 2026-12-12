#ifndef COMIC_PAGE_LABEL_H
#define COMIC_PAGE_LABEL_H

#include "double_page_spread.h"

#include <QLabel>

class ComicPageLabel : public QLabel
{
public:
    explicit ComicPageLabel(QWidget *parent = nullptr);
    void setBookFoldShadow(bool enabled, const DoublePageSpread &spread);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    bool foldShadowEnabled = false;
    DoublePageSpread foldSpread;
};

#endif
