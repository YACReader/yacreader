#include "double_page_spread.h"

#include <QObject>
#include <QTest>

#include <cmath>

namespace {

// the position of the seam along the axis that crosses it: the middle of the gap
qreal seamPosition(const DoublePageSpread &spread)
{
    const bool sideBySide = spread.seamOrientation == Qt::Vertical;
    const QRect &first = spread.firstPageRect;
    const QRect &second = spread.secondPageRect;
    const bool firstAtStart = sideBySide ? first.left() < second.left() : first.top() < second.top();
    const QRect &start = firstAtStart ? first : second;
    const QRect &end = firstAtStart ? second : first;
    const int startEdge = sideBySide ? start.left() + start.width() : start.top() + start.height();
    const int endEdge = sideBySide ? end.left() : end.top();
    return (startEdge + endEdge) / 2.0;
}

qreal spreadLength(const DoublePageSpread &spread)
{
    return spread.seamOrientation == Qt::Vertical ? spread.size.width() : spread.size.height();
}

// fit modes of the viewer, for a viewport of `viewport`
QSize fitToWidth(const QSize &image, const QSize &viewport)
{
    return image.scaled(viewport.width(), 0, Qt::KeepAspectRatioByExpanding);
}

QSize fitToHeight(const QSize &image, const QSize &viewport)
{
    return image.scaled(0, viewport.height(), Qt::KeepAspectRatioByExpanding);
}

QSize fitFullPage(const QSize &image, const QSize &viewport)
{
    return image.scaled(viewport, Qt::KeepAspectRatio);
}

// the gap on screen once the spread with `imageGap` is fitted
qreal screenGap(const QSize &spreadSize, Qt::Orientation orientation, int imageGap, const std::function<QSize(const QSize &)> &fit)
{
    const bool sideBySide = orientation == Qt::Vertical;
    const QSize imageSize = sideBySide ? QSize(spreadSize.width() + imageGap, spreadSize.height())
                                       : QSize(spreadSize.width(), spreadSize.height() + imageGap);
    const QSize screenSize = fit(imageSize);
    const qreal scale = sideBySide ? qreal(screenSize.width()) / imageSize.width() : qreal(screenSize.height()) / imageSize.height();
    return imageGap * scale;
}

} // namespace

class DoublePageSpreadTest : public QObject
{
    Q_OBJECT

private slots:
    void equalPagesTouchAtTheCenter();
    void narrowerPageIsAlignedToTheSeam();
    void seamIsCenteredForAnyPair_data();
    void seamIsCenteredForAnyPair();
    void pagesGetTheSameHeight();
    void gapIsCenteredOnTheSeam();
    void readingOrder_data();
    void readingOrder();
    void stackedPagesGetTheSameWidth();
    void packedLayoutKeepsThePreviousOutput();
    void invalidInput();
    void normalizedRect();
    void imageGapIsTheScreenGapOnScreen_data();
    void imageGapIsTheScreenGapOnScreen();
    void imageGapIsCappedAndCanBeOff();
};

void DoublePageSpreadTest::equalPagesTouchAtTheCenter()
{
    const auto spread = layoutDoublePageSpread(QSize(1000, 1500), QSize(1000, 1500), 0, false, 0, true);

    QVERIFY(spread.isValid());
    QCOMPARE(spread.size, QSize(2000, 1500));
    QCOMPARE(spread.firstPageRect, QRect(0, 0, 1000, 1500));
    QCOMPARE(spread.secondPageRect, QRect(1000, 0, 1000, 1500));
    QCOMPARE(spread.seamOrientation, Qt::Vertical);
    QCOMPARE(spread.gap, 0);
    QVERIFY(spread.coversImage());
}

void DoublePageSpreadTest::narrowerPageIsAlignedToTheSeam()
{
    const auto spread = layoutDoublePageSpread(QSize(800, 1500), QSize(1000, 1500), 0, false, 0, true);

    QCOMPARE(spread.size, QSize(2000, 1500));
    QCOMPARE(spread.firstPageRect, QRect(200, 0, 800, 1500));
    QCOMPARE(spread.secondPageRect, QRect(1000, 0, 1000, 1500));
    QVERIFY(!spread.coversImage());
}

void DoublePageSpreadTest::seamIsCenteredForAnyPair_data()
{
    QTest::addColumn<QSize>("first");
    QTest::addColumn<QSize>("second");
    QTest::addColumn<int>("rotation");
    QTest::addColumn<bool>("manga");
    QTest::addColumn<int>("gap");

    QTest::newRow("wider first page") << QSize(1100, 1600) << QSize(990, 1600) << 0 << false << 0;
    QTest::newRow("taller second page") << QSize(1000, 1500) << QSize(700, 1200) << 0 << false << 0;
    QTest::newRow("manga") << QSize(1000, 1500) << QSize(1200, 1500) << 0 << true << 0;
    QTest::newRow("upside down") << QSize(1000, 1500) << QSize(1200, 1500) << 180 << false << 0;
    QTest::newRow("stacked") << QSize(1500, 1000) << QSize(1500, 900) << 90 << false << 0;
    QTest::newRow("stacked upside down") << QSize(1500, 1000) << QSize(1400, 900) << 270 << true << 0;
    QTest::newRow("gap") << QSize(1100, 1600) << QSize(990, 1600) << 0 << false << 40;
    QTest::newRow("odd gap") << QSize(1100, 1600) << QSize(990, 1600) << 0 << true << 33;
    QTest::newRow("stacked gap") << QSize(1500, 1000) << QSize(1500, 900) << 270 << false << 12;
}

void DoublePageSpreadTest::seamIsCenteredForAnyPair()
{
    QFETCH(QSize, first);
    QFETCH(QSize, second);
    QFETCH(int, rotation);
    QFETCH(bool, manga);
    QFETCH(int, gap);

    const auto spread = layoutDoublePageSpread(first, second, rotation, manga, gap, true);

    QVERIFY(spread.isValid());
    QCOMPARE(spread.gap, gap);
    QCOMPARE(seamPosition(spread), spreadLength(spread) / 2);
    QVERIFY(QRect(QPoint(0, 0), spread.size).contains(spread.firstPageRect));
    QVERIFY(QRect(QPoint(0, 0), spread.size).contains(spread.secondPageRect));
    QVERIFY(!spread.firstPageRect.intersects(spread.secondPageRect));
}

void DoublePageSpreadTest::pagesGetTheSameHeight()
{
    const auto spread = layoutDoublePageSpread(QSize(1000, 1500), QSize(500, 750), 0, false, 0, true);

    QCOMPARE(spread.size, QSize(2000, 1500));
    QCOMPARE(spread.secondPageRect, QRect(1000, 0, 1000, 1500));
}

void DoublePageSpreadTest::gapIsCenteredOnTheSeam()
{
    const auto spread = layoutDoublePageSpread(QSize(1000, 1500), QSize(1000, 1500), 0, false, 32, true);

    QCOMPARE(spread.size, QSize(2032, 1500));
    QCOMPARE(spread.firstPageRect, QRect(0, 0, 1000, 1500));
    QCOMPARE(spread.secondPageRect, QRect(1032, 0, 1000, 1500));
    QCOMPARE(spread.sizeWithoutGap(), QSize(2000, 1500));
    QVERIFY(!spread.coversImage());

    const auto negativeGap = layoutDoublePageSpread(QSize(1000, 1500), QSize(1000, 1500), 0, false, -8, true);
    QCOMPARE(negativeGap.gap, 0);
    QCOMPARE(negativeGap.size, QSize(2000, 1500));
}

void DoublePageSpreadTest::readingOrder_data()
{
    QTest::addColumn<int>("rotation");
    QTest::addColumn<bool>("manga");
    QTest::addColumn<bool>("firstPageAtStart");

    QTest::newRow("0") << 0 << false << true;
    QTest::newRow("0 manga") << 0 << true << false;
    QTest::newRow("90") << 90 << false << true;
    QTest::newRow("90 manga") << 90 << true << false;
    QTest::newRow("180") << 180 << false << false;
    QTest::newRow("180 manga") << 180 << true << true;
    QTest::newRow("270") << 270 << false << false;
    QTest::newRow("270 manga") << 270 << true << true;
}

void DoublePageSpreadTest::readingOrder()
{
    QFETCH(int, rotation);
    QFETCH(bool, manga);
    QFETCH(bool, firstPageAtStart);

    const auto spread = layoutDoublePageSpread(QSize(1000, 1000), QSize(1000, 1000), rotation, manga, 0, true);
    const bool sideBySide = rotation == 0 || rotation == 180;

    QCOMPARE(spread.seamOrientation, sideBySide ? Qt::Vertical : Qt::Horizontal);
    const QPoint start(0, 0);
    const QPoint end = sideBySide ? QPoint(1000, 0) : QPoint(0, 1000);
    QCOMPARE(spread.firstPageRect.topLeft(), firstPageAtStart ? start : end);
    QCOMPARE(spread.secondPageRect.topLeft(), firstPageAtStart ? end : start);
}

void DoublePageSpreadTest::stackedPagesGetTheSameWidth()
{
    const auto spread = layoutDoublePageSpread(QSize(1500, 1000), QSize(750, 400), 90, false, 0, true);

    QCOMPARE(spread.seamOrientation, Qt::Horizontal);
    QCOMPARE(spread.size, QSize(1500, 2000));
    QCOMPARE(spread.firstPageRect, QRect(0, 0, 1500, 1000));
    QCOMPARE(spread.secondPageRect, QRect(0, 1000, 1500, 800));
}

void DoublePageSpreadTest::packedLayoutKeepsThePreviousOutput()
{
    const auto spread = layoutDoublePageSpread(QSize(800, 1500), QSize(1000, 1500), 0, false, 0, false);
    QCOMPARE(spread.size, QSize(1800, 1500));
    QCOMPARE(spread.firstPageRect, QRect(0, 0, 800, 1500));
    QCOMPARE(spread.secondPageRect, QRect(800, 0, 1000, 1500));
    QVERIFY(spread.coversImage());

    const auto manga = layoutDoublePageSpread(QSize(800, 1500), QSize(1000, 1500), 0, true, 0, false);
    QCOMPARE(manga.size, QSize(1800, 1500));
    QCOMPARE(manga.secondPageRect, QRect(0, 0, 1000, 1500));
    QCOMPARE(manga.firstPageRect, QRect(1000, 0, 800, 1500));
}

void DoublePageSpreadTest::invalidInput()
{
    QVERIFY(!layoutDoublePageSpread(QSize(), QSize(1000, 1500), 0, false, 0, true).isValid());
    QVERIFY(!layoutDoublePageSpread(QSize(1000, 1500), QSize(1000, 0), 0, false, 0, true).isValid());
    QVERIFY(!layoutDoublePageSpread(QSize(1000, 1500), QSize(1000, 1500), 45, false, 0, true).isValid());

    const DoublePageSpread invalid;
    QVERIFY(!invalid.isValid());
    QVERIFY(!invalid.coversImage());
    QCOMPARE(invalid.sizeWithoutGap(), QSize());
    QCOMPARE(invalid.normalizedRect(QRect(0, 0, 10, 10)), QRectF());
}

void DoublePageSpreadTest::normalizedRect()
{
    const auto spread = layoutDoublePageSpread(QSize(1000, 1500), QSize(1000, 1500), 0, false, 0, true);

    QCOMPARE(spread.normalizedRect(spread.firstPageRect), QRectF(0, 0, 0.5, 1));
    QCOMPARE(spread.normalizedRect(spread.secondPageRect), QRectF(0.5, 0, 0.5, 1));
}

void DoublePageSpreadTest::imageGapIsTheScreenGapOnScreen_data()
{
    QTest::addColumn<QSize>("spreadSize");
    QTest::addColumn<int>("orientation");
    QTest::addColumn<int>("fitMode");
    QTest::addColumn<int>("gap");

    // fit modes: 0 width, 1 height, 2 full page
    QTest::newRow("to width, 4K scan") << QSize(4000, 3000) << int(Qt::Vertical) << 0 << 32;
    QTest::newRow("to width, small scan") << QSize(1200, 900) << int(Qt::Vertical) << 0 << 32;
    QTest::newRow("to height") << QSize(4000, 3000) << int(Qt::Vertical) << 1 << 32;
    QTest::newRow("full page, wide spread") << QSize(4000, 1500) << int(Qt::Vertical) << 2 << 128;
    QTest::newRow("full page, tall spread") << QSize(2000, 3000) << int(Qt::Vertical) << 2 << 2;
    QTest::newRow("stacked, to height") << QSize(1500, 4000) << int(Qt::Horizontal) << 1 << 64;
    QTest::newRow("stacked, full page") << QSize(1500, 4000) << int(Qt::Horizontal) << 2 << 16;
}

void DoublePageSpreadTest::imageGapIsTheScreenGapOnScreen()
{
    QFETCH(QSize, spreadSize);
    QFETCH(int, orientation);
    QFETCH(int, fitMode);
    QFETCH(int, gap);

    const QSize viewport(1920, 1080);
    const std::function<QSize(const QSize &)> fit = [&](const QSize &image) {
        switch (fitMode) {
        case 0:
            return fitToWidth(image, viewport);
        case 1:
            return fitToHeight(image, viewport);
        default:
            return fitFullPage(image, viewport);
        }
    };
    const auto seamOrientation = static_cast<Qt::Orientation>(orientation);

    const int imageGap = doublePageImageGap(spreadSize, seamOrientation, gap, viewport, fit);

    QVERIFY(imageGap > 0);
    QVERIFY2(std::abs(screenGap(spreadSize, seamOrientation, imageGap, fit) - gap) <= 1,
             qPrintable(QStringLiteral("image gap %1 is %2 px on screen")
                                .arg(imageGap)
                                .arg(screenGap(spreadSize, seamOrientation, imageGap, fit))));
}

void DoublePageSpreadTest::imageGapIsCappedAndCanBeOff()
{
    const auto fit = [](const QSize &image) { return image; };

    QCOMPARE(doublePageImageGap(QSize(2000, 1500), Qt::Vertical, 0, QSize(1920, 1080), fit), 0);
    QCOMPARE(doublePageImageGap(QSize(), Qt::Vertical, 32, QSize(1920, 1080), fit), 0);
    QCOMPARE(doublePageImageGap(QSize(2000, 1500), Qt::Vertical, 32, QSize(1920, 1080), { }), 0);
    // full resolution: the image pixels are the screen pixels
    QCOMPARE(doublePageImageGap(QSize(2000, 1500), Qt::Vertical, 32, QSize(1920, 1080), fit), 32);
    // at most a quarter of the viewport along the pages
    QCOMPARE(doublePageImageGap(QSize(2000, 1500), Qt::Vertical, 128, QSize(100, 1080), fit), 25);
    QCOMPARE(doublePageImageGap(QSize(1500, 2000), Qt::Horizontal, 128, QSize(1920, 200), fit), 50);
    QCOMPARE(doublePageImageGap(QSize(2000, 1500), Qt::Vertical, 32, QSize(3, 1080), fit), 0);
}

QTEST_APPLESS_MAIN(DoublePageSpreadTest)

#include "main.moc"
