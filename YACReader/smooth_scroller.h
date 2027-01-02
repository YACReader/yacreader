#ifndef SMOOTH_SCROLLER_H
#define SMOOTH_SCROLLER_H

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

class QScrollBar;

// Distance in pixels for a wheel event (positive is down). A step is a part of
// the viewport height, because the pages grow with the viewport, multiplied by the
// system wheel setting. systemLines < 0 means one page per step.
int wheelScrollDistance(int angleDelta, int viewportHeight, int systemLines);

// Critically damped spring: moves to the target without bouncing, and keeps its
// speed when the target moves. The result does not depend on the frame rate.
class ScrollSpring
{
public:
    void reset(double newPosition);
    // In 1/s. A higher value follows the target more closely.
    void setStiffness(double newStiffness) { stiffness = newStiffness; }
    void setTarget(double newTarget);
    // Moves the position and the target together.
    void shift(double delta);
    void advance(double seconds);

    double position() const { return currentPosition; }
    double target() const { return currentTarget; }
    bool isSettled() const;

private:
    double currentPosition = 0.0;
    double currentTarget = 0.0;
    double velocity = 0.0; // pixels per second
    double stiffness = 25.0;
};

// Moves a scroll bar with a ScrollSpring, once per refresh of its screen.
//
// A scrollTo() movement has a nominal time of 250 ms at constant speed, and the
// spring only smooths the way to its target. So the speed of a held key does not
// depend on the shape of the spring. Wheel and drag movements have no nominal time.
class SmoothScroller : public QObject
{
    Q_OBJECT
public:
    explicit SmoothScroller(QScrollBar *scrollBar, QObject *parent = nullptr);

    // Adds to the distance that is still pending. Changing the direction drops
    // the pending distance and starts from the visible position.
    void scrollBy(int delta, bool animated);
    void scrollTo(int position, bool animated);
    // Follows the pointer closely, but moves once per screen refresh, because the
    // mouse events do not arrive at the rate of the screen.
    void dragBy(double delta, bool animated);
    void stop();
    // True during the nominal time of a scrollTo() movement. The spring can need a bit
    // longer for the last pixels, but new input must not wait for that.
    bool isMoving() const;
    // Where the scrollTo() movement nominally is: its target after the nominal time.
    // The visible position for any other movement.
    int nominalPosition() const;

signals:
    void scrolled();

private:
    void syncWithScrollBar();
    void setScrollBarPosition(int position);
    void step();
    void moveTo(int position, bool animated);
    void animateTo(double target, double stiffness);
    void startMovement(int from, int distance);

    QScrollBar *scrollBar;
    ScrollSpring spring;
    QTimer frameTimer;
    QElapsedTimer frameClock;
    int lastScrollBarPosition = 0;

    QElapsedTimer movementClock; // valid only during a scrollTo() movement
    int movementStart = 0;
    int movementDistance = 0;

    double dragRemainder = 0.0; // part of a pixel that the scroll bar cannot show
};

#endif // SMOOTH_SCROLLER_H
