#include "smooth_scroller.h"

#include <QElapsedTimer>
#include <QScrollBar>
#include <QTest>

#include <algorithm>

class SmoothScrollerTest : public QObject
{
    Q_OBJECT

private slots:
    void springDoesNotDependOnFrameRate();
    void springNeverPassesTheTarget();
    void springIsCloseToTheTargetAfterNominalTime();
    void reachesTheTarget();
    void wheelDistance_data();
    void wheelDistance();
    void wheelStepsDoNotAccelerate_data();
    void wheelStepsDoNotAccelerate();
    void heldKeyMovesAtNominalSpeed();
    void acceptsInputAfterNominalTime();
    void nominalPositionDoesNotReachTheEndEarly_data();
    void nominalPositionDoesNotReachTheEndEarly();
    void changingDirectionTurnsBackAtOnce();
    void dragKeepsPartsOfPixels();
    void dragStaysCloseToThePointer();
    void dragTurnsBackAtTheEnd();
    void staysInRange();
    void followsLayoutCorrections();
    void stopKeepsThePosition();
    void emptyWheelEventKeepsThePendingDistance();
    void keyAfterFastWheelDoesNotGoBack_data();
    void keyAfterFastWheelDoesNotGoBack();
    void onlyKeysAreAheadOfTheVisiblePosition();
    void pressingTheHandleStops();
    void scrollBarActionsStop();
    void jumpsWithoutAnimation();
};

void SmoothScrollerTest::springDoesNotDependOnFrameRate()
{
    ScrollSpring slow;
    ScrollSpring fast;
    slow.setTarget(1000);
    fast.setTarget(1000);
    for (int i = 0; i < 6; ++i)
        slow.advance(1.0 / 60);
    for (int i = 0; i < 24; ++i)
        fast.advance(1.0 / 240);
    QVERIFY(qAbs(slow.position() - fast.position()) < 0.001);
    QVERIFY(slow.position() > 500 && slow.position() < 1000);
}

void SmoothScrollerTest::springNeverPassesTheTarget()
{
    ScrollSpring spring;
    spring.setTarget(5000);
    for (int i = 0; i < 10; ++i)
        spring.advance(0.007);

    // A closer target while the spring moves at full speed.
    const double target = spring.position() + 20;
    spring.setTarget(target);
    double previous = spring.position();
    for (int i = 0; i < 200; ++i) {
        spring.advance(0.007);
        QVERIFY(spring.position() >= previous);
        QVERIFY(spring.position() <= target);
        previous = spring.position();
    }
    QVERIFY(spring.isSettled());
}

void SmoothScrollerTest::springIsCloseToTheTargetAfterNominalTime()
{
    ScrollSpring spring;
    spring.setTarget(1000);
    spring.advance(0.25);
    QVERIFY(spring.position() >= 985);
}

void SmoothScrollerTest::reachesTheTarget()
{
    QScrollBar bar;
    bar.setRange(0, 10000);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(120, true);
    QTRY_COMPARE(bar.value(), 120);
}

void SmoothScrollerTest::wheelDistance_data()
{
    QTest::addColumn<int>("angleDelta");
    QTest::addColumn<int>("viewportHeight");
    QTest::addColumn<int>("systemLines");
    QTest::addColumn<int>("distance");
    QTest::newRow("down") << -120 << 1000 << 3 << 150;
    QTest::newRow("up") << 120 << 1000 << 3 << -150;
    QTest::newRow("large viewport") << -120 << 1680 << 3 << 252;
    QTest::newRow("small viewport") << -120 << 600 << 3 << 120;
    QTest::newRow("high resolution wheel") << -12 << 1000 << 3 << 15;
    QTest::newRow("system setting slow") << -120 << 1000 << 1 << 50;
    QTest::newRow("system setting fast") << -120 << 1000 << 6 << 300;
    QTest::newRow("limit, many steps") << -1200 << 1000 << 3 << 500;
    QTest::newRow("limit, many lines") << 120 << 1000 << 30 << -500;
    QTest::newRow("limit, page per step") << -120 << 1000 << -1 << 500;
}

void SmoothScrollerTest::wheelDistance()
{
    QFETCH(int, angleDelta);
    QFETCH(int, viewportHeight);
    QFETCH(int, systemLines);
    QTEST(wheelScrollDistance(angleDelta, viewportHeight, systemLines), "distance");
}

void SmoothScrollerTest::wheelStepsDoNotAccelerate_data()
{
    QTest::addColumn<int>("interval");
    QTest::addColumn<int>("delta");
    QTest::newRow("very fast") << 15 << 150;
    QTest::newRow("fast") << 50 << 150;
    QTest::newRow("backward") << 50 << -150;
    QTest::newRow("slow") << 270 << 150;
}

void SmoothScrollerTest::wheelStepsDoNotAccelerate()
{
    QFETCH(int, interval);
    QFETCH(int, delta);
    QScrollBar bar;
    bar.setRange(0, 100000);
    bar.setValue(50000);
    SmoothScroller scroller(&bar);
    for (int i = 0; i < 8; ++i) {
        scroller.scrollBy(delta, true);
        QTest::qWait(interval);
    }
    QTest::qWait(600);
    QCOMPARE(bar.value(), 50000 + 8 * delta);
}

void SmoothScrollerTest::heldKeyMovesAtNominalSpeed()
{
    QScrollBar bar;
    bar.setRange(0, 100000);
    SmoothScroller scroller(&bar);
    QElapsedTimer clock;
    double expected = 0.0;
    for (int i = 0; i < 20; ++i) {
        // The real time between the steps, a busy machine can wait much longer than 33 ms.
        if (clock.isValid())
            expected += 1500 * std::min(1.0, clock.nsecsElapsed() / 250e6);
        clock.start();
        scroller.scrollTo(scroller.nominalPosition() + 1500, true);
        QTest::qWait(33);
    }
    expected += 1500;
    QTest::qWait(900);
    qInfo("spring %d, expected %d", bar.value(), qRound(expected));
    QVERIFY(qAbs(bar.value() - expected) <= expected * 0.05);
}

void SmoothScrollerTest::acceptsInputAfterNominalTime()
{
    QScrollBar bar;
    bar.setRange(0, 1700);
    SmoothScroller scroller(&bar);
    scroller.scrollTo(1700, true);
    QVERIFY(scroller.isMoving());
    QVERIFY(scroller.nominalPosition() < 1700);
    QTest::qWait(255);
    QVERIFY(!scroller.isMoving());
    QCOMPARE(scroller.nominalPosition(), 1700);
    QTRY_COMPARE(bar.value(), 1700);
}

void SmoothScrollerTest::nominalPositionDoesNotReachTheEndEarly_data()
{
    QTest::addColumn<int>("start");
    QTest::addColumn<int>("step");
    QTest::newRow("forward") << 900 << 800;
    QTest::newRow("backward") << 100 << -800;
    QTest::newRow("full step") << 200 << 800;
    QTest::newRow("10 px left") << 990 << 800;
    QTest::newRow("5 px left") << 995 << 800;
    QTest::newRow("1 px left") << 999 << 800;
}

void SmoothScrollerTest::nominalPositionDoesNotReachTheEndEarly()
{
    QFETCH(int, start);
    QFETCH(int, step);
    QScrollBar bar;
    bar.setRange(0, 1000);
    bar.setValue(start);
    const int end = step > 0 ? 1000 : 0;

    // A held key, close to the end of the comic.
    SmoothScroller scroller(&bar);
    QElapsedTimer clock;
    clock.start();
    while (scroller.nominalPosition() != end && clock.elapsed() < 2000) {
        scroller.scrollTo(scroller.nominalPosition() + step, true);
        QTest::qWait(33);
    }
    const qint64 elapsed = clock.elapsed();
    QVERIFY(elapsed < 600);

    // Before the nominal time (minus the last half pixel, which is rounded), only a
    // page that has arrived can be at the end.
    const qint64 nominalTime = static_cast<qint64>(250 * (1.0 - 0.5 / qAbs(end - start)));
    QVERIFY(bar.value() == end || elapsed >= nominalTime);
    QTRY_COMPARE(bar.value(), end);
}

void SmoothScrollerTest::changingDirectionTurnsBackAtOnce()
{
    QScrollBar bar;
    bar.setRange(0, 10000);
    bar.setValue(5000);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(3000, true);
    QTRY_VERIFY(bar.value() > 5000);
    const int turn = bar.value();
    scroller.scrollBy(-120, true);
    QTest::qWait(600);
    QCOMPARE(bar.value(), turn - 120);
}

void SmoothScrollerTest::dragKeepsPartsOfPixels()
{
    for (bool animated : { true, false }) {
        for (double delta : { 0.25, -0.25 }) {
            QScrollBar bar;
            bar.setRange(0, 1000);
            bar.setValue(500);
            SmoothScroller scroller(&bar);
            for (int i = 0; i < 80; ++i) {
                scroller.dragBy(delta, animated);
                QTest::qWait(1);
            }
            QTest::qWait(150);
            QCOMPARE(bar.value(), 500 + qRound(80 * delta));
        }
    }
}

void SmoothScrollerTest::dragStaysCloseToThePointer()
{
    QScrollBar bar;
    bar.setRange(0, 1000);
    SmoothScroller scroller(&bar);
    scroller.dragBy(100, true);
    QVERIFY(!scroller.isMoving());
    QTest::qWait(60);
    QVERIFY(bar.value() >= 90);
    QTRY_COMPARE(bar.value(), 100);
}

void SmoothScrollerTest::dragTurnsBackAtTheEnd()
{
    QScrollBar bar;
    bar.setRange(0, 100);
    SmoothScroller scroller(&bar);
    scroller.dragBy(500, true);
    scroller.dragBy(-20, true);
    QTest::qWait(200);
    QCOMPARE(bar.value(), 80);
}

void SmoothScrollerTest::staysInRange()
{
    QScrollBar bar;
    bar.setRange(0, 100);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(5000, true);
    QTRY_COMPARE(bar.value(), 100);
    scroller.scrollBy(120, true);
    QTest::qWait(50);
    QCOMPARE(bar.value(), 100);

    // The range becomes smaller during the movement.
    bar.setRange(0, 10000);
    scroller.scrollBy(5000, true);
    QTRY_VERIFY(bar.value() > 200);
    bar.setRange(0, 1000);
    QTRY_COMPARE(bar.value(), 1000);
}

void SmoothScrollerTest::followsLayoutCorrections()
{
    QScrollBar bar;
    bar.setRange(0, 10000);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(1000, true);
    QTRY_VERIFY(bar.value() > 0);
    bar.setValue(bar.value() + 3000);
    QTRY_COMPARE(bar.value(), 4000);
}

void SmoothScrollerTest::stopKeepsThePosition()
{
    QScrollBar bar;
    bar.setRange(0, 10000);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(5000, true);
    QTRY_VERIFY(bar.value() > 0);
    scroller.stop();
    const int position = bar.value();
    QTest::qWait(50);
    QCOMPARE(bar.value(), position);
}

void SmoothScrollerTest::emptyWheelEventKeepsThePendingDistance()
{
    QScrollBar bar;
    bar.setRange(0, 10000);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(1000, true);
    QTRY_VERIFY(bar.value() > 0);
    scroller.scrollBy(0, true);
    QTRY_COMPARE(bar.value(), 1000);
}

void SmoothScrollerTest::keyAfterFastWheelDoesNotGoBack_data()
{
    QTest::addColumn<int>("direction");
    QTest::newRow("forward") << 1;
    QTest::newRow("backward") << -1;
}

void SmoothScrollerTest::keyAfterFastWheelDoesNotGoBack()
{
    QFETCH(int, direction);
    QScrollBar bar;
    bar.setRange(0, 100000);
    bar.setValue(50000);
    SmoothScroller scroller(&bar);
    for (int i = 0; i < 30; ++i) {
        scroller.scrollBy(direction * 500, true);
        QTest::qWait(15);
    }
    const int visible = bar.value();
    QVERIFY((visible - 50000) * direction > 0);
    scroller.scrollTo(scroller.nominalPosition() + direction * 800, true);
    QTest::qWait(600);
    QCOMPARE(bar.value(), visible + direction * 800);
}

void SmoothScrollerTest::onlyKeysAreAheadOfTheVisiblePosition()
{
    QScrollBar bar;
    bar.setRange(0, 1000);
    SmoothScroller scroller(&bar);

    // Towards the end, so a position ahead of the page would turn it too early.
    scroller.dragBy(1000, true);
    QCOMPARE(scroller.nominalPosition(), bar.value());
    scroller.stop();
    bar.setValue(0);

    scroller.scrollBy(1000, true);
    QCOMPARE(scroller.nominalPosition(), bar.value());
    QVERIFY(!scroller.isMoving());
    QTest::qWait(50);
    QVERIFY(bar.value() > 0 && bar.value() < 1000);
    QCOMPARE(scroller.nominalPosition(), bar.value());

    scroller.scrollTo(1000, true);
    QVERIFY(scroller.isMoving());
    QTest::qWait(255);
    QCOMPARE(scroller.nominalPosition(), 1000);
}

void SmoothScrollerTest::pressingTheHandleStops()
{
    QScrollBar bar;
    bar.setRange(0, 10000);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(5000, true);
    QTRY_VERIFY(bar.value() > 0);
    bar.setSliderDown(true);
    bar.setSliderPosition(7000);
    bar.setSliderDown(false);
    QTest::qWait(50);
    QCOMPARE(bar.value(), 7000);
}

void SmoothScrollerTest::scrollBarActionsStop()
{
    QScrollBar bar;
    bar.setRange(0, 10000);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(5000, true);
    QTRY_VERIFY(bar.value() > 0);
    bar.triggerAction(QAbstractSlider::SliderToMinimum);
    QTest::qWait(50);
    QCOMPARE(bar.value(), 0);
}

void SmoothScrollerTest::jumpsWithoutAnimation()
{
    QScrollBar bar;
    bar.setRange(0, 10000);
    SmoothScroller scroller(&bar);
    scroller.scrollBy(120, false);
    QVERIFY(!scroller.isMoving());
    QCOMPARE(bar.value(), 120);
}

QTEST_MAIN(SmoothScrollerTest)
#include "main.moc"
