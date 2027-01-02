#include "page_slider.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyleOptionSlider>
#include <QToolTip>

namespace {

class PageSliderTrack : public QSlider
{
public:
    explicit PageSliderTrack(QWidget *parent)
        : QSlider(Qt::Horizontal, parent)
    {
        setFocusPolicy(Qt::NoFocus);
        setTracking(false);
        setTickPosition(QSlider::TicksBelow);
        connect(this, &QSlider::rangeChanged, this, &PageSliderTrack::updateTicks);
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QSlider::resizeEvent(event);
        updateTicks();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            setSliderDown(true);
            seek(event->position().toPoint().x());
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (isSliderDown())
            seek(event->position().toPoint().x());
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            QToolTip::hideText();
            setSliderDown(false);
        }
    }

private:
    void updateTicks()
    {
        // Keep at least four pixels between ticks on long books or narrow windows.
        const int slotsAvailable = qMax(1, width() / 4);
        setTickInterval(qMax(1, (maximum() - minimum() + slotsAvailable - 1) / slotsAvailable));
    }

    void seek(int x)
    {
        QStyleOptionSlider option;
        initStyleOption(&option);
        const auto groove = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
        const auto handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        const int offset = x - groove.left() - handle.width() / 2;
        setSliderPosition(QStyle::sliderValueFromPosition(minimum(), maximum(), offset, groove.width() - handle.width(), option.upsideDown));
        const auto text = QString("%1 / %2").arg(sliderPosition()).arg(maximum());
        QToolTip::showText(mapToGlobal(QPoint(x, -fontMetrics().height() - 26)), text, this);
    }
};

} // namespace

PageSlider::PageSlider(QWidget *parent)
    : QWidget(parent), slider(new PageSliderTrack(this)), pageLabel(new QLabel(this))
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(slider, 1);
    layout->addWidget(pageLabel);
    pageLabel->setAlignment(Qt::AlignCenter);

    connect(slider, &QSlider::sliderMoved, this, [this](int page) {
        pageLabel->setText(QString("%1/%2").arg(page).arg(slider->maximum()));
    });
    connect(slider, &QSlider::valueChanged, this, [this](int page) {
        // The slider displays one-based page numbers. Viewer::goTo uses a zero-based index.
        emit goToPage(page - 1);
    });
}

void PageSlider::setReadingProgress(int page, int total, const QString &pages, bool doubleMangaPage)
{
    if (slider->isSliderDown() || total < 1)
        return;

    const QSignalBlocker blocker(slider);
    if (slider->maximum() != total || slider->minimum() != 1) {
        slider->setRange(1, total);
        pageLabel->setMinimumWidth(pageLabel->fontMetrics().horizontalAdvance(QString("%1/%1").arg(total)));
    }
    slider->setInvertedAppearance(doubleMangaPage);
    slider->setValue(page);
    pageLabel->setText(pages);
}
