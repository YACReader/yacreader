#ifndef PAGE_SLIDER_H
#define PAGE_SLIDER_H

#include <QWidget>

class QLabel;
class QSlider;

class PageSlider : public QWidget
{
    Q_OBJECT

public:
    explicit PageSlider(QWidget *parent = nullptr);

public slots:
    void setReadingProgress(int page, int total, const QString &pages, bool doubleMangaPage);

signals:
    void goToPage(unsigned int page);

private:
    QSlider *slider;
    QLabel *pageLabel;
};

#endif
