#include "smooth_scroller.h"

#include <QScreen>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {
// Stiffness in 1/s: half of the distance takes about 70 ms, 99% about 265 ms.
constexpr double kScrollStiffness = 25.0;
constexpr double kDragStiffness = 150.0;
constexpr double kSettledDistance = 0.5;
constexpr qint64 kMovementMs = 250;

constexpr double kWheelStepRatio = 0.15;
constexpr double kMinWheelStep = 120.0;
// Keeps half of the previous view on screen, so the reader does not get lost.
constexpr double kMaxWheelEventRatio = 0.5;
constexpr double kDefaultSystemLines = 3.0;
}

int wheelScrollDistance(int angleDelta, int viewportHeight, int systemLines)
{
    const double limit = viewportHeight * kMaxWheelEventRatio;
    const double step = systemLines < 0
            ? viewportHeight
            : std::max(kMinWheelStep, viewportHeight * kWheelStepRatio) * systemLines / kDefaultSystemLines;
    return qRound(std::clamp(-angleDelta / double(QWheelEvent::DefaultDeltasPerStep) * step, -limit, limit));
}

void ScrollSpring::reset(double newPosition)
{
    currentPosition = newPosition;
    currentTarget = newPosition;
    velocity = 0.0;
}

void ScrollSpring::setTarget(double newTarget)
{
    currentTarget = newTarget;

    // A speed away from the target, or too high for the distance that is left,
    // would make the spring go past the target.
    const double distance = currentTarget - currentPosition;
    const double maxSpeed = stiffness * std::abs(distance);
    velocity = distance >= 0.0 ? std::clamp(velocity, 0.0, maxSpeed) : std::clamp(velocity, -maxSpeed, 0.0);
}

void ScrollSpring::shift(double delta)
{
    currentPosition += delta;
    currentTarget += delta;
}

void ScrollSpring::advance(double seconds)
{
    const double offset = currentPosition - currentTarget;
    const double k = (velocity + stiffness * offset) * seconds;
    const double decay = std::exp(-stiffness * seconds);
    currentPosition = currentTarget + (offset + k) * decay;
    velocity = (velocity - stiffness * k) * decay;
}

bool ScrollSpring::isSettled() const
{
    return std::abs(currentTarget - currentPosition) < kSettledDistance;
}

SmoothScroller::SmoothScroller(QScrollBar *scrollBar, QObject *parent)
    : QObject(parent), scrollBar(scrollBar)
{
    frameTimer.setTimerType(Qt::PreciseTimer);
    connect(&frameTimer, &QTimer::timeout, this, &SmoothScroller::step);

    // The user takes control of the scroll bar: handle, arrows, Home, End...
    // SliderMove is also what setSliderPosition() reports for our own steps.
    connect(scrollBar, &QScrollBar::sliderPressed, this, &SmoothScroller::stop);
    connect(scrollBar, &QScrollBar::actionTriggered, this, [this](int action) {
        if (action != QAbstractSlider::SliderMove) {
            stop();
        }
    });
}

void SmoothScroller::scrollBy(int delta, bool animated)
{
    if (delta == 0) {
        return;
    }

    syncWithScrollBar();

    const double pending = frameTimer.isActive() ? spring.target() - spring.position() : 0.0;
    if (pending * delta > 0.0) {
        scrollTo(qRound(spring.target()) + delta, animated);
        return;
    }

    const int from = scrollBar->sliderPosition();
    const int position = std::clamp(from + delta, scrollBar->minimum(), scrollBar->maximum());
    startMovement(from, position - from);
    moveTo(position, animated);
}

void SmoothScroller::scrollTo(int position, bool animated)
{
    // Only the distance that is really possible counts, otherwise the nominal
    // position would reach the end long before the page does.
    position = std::clamp(position, scrollBar->minimum(), scrollBar->maximum());

    syncWithScrollBar();
    if (animated && frameTimer.isActive() && qRound(spring.target()) == position) {
        return; // already on the way, a held key must not restart the movement
    }

    const int from = nominalPosition();
    startMovement(from, position - from);
    moveTo(position, animated);
}

void SmoothScroller::moveTo(int position, bool animated)
{
    if (!animated) {
        stop();
        setScrollBarPosition(position);
        emit scrolled();
        return;
    }

    animateTo(position, kScrollStiffness);
}

void SmoothScroller::dragBy(double delta, bool animated)
{
    syncWithScrollBar();
    movementClock.invalidate();

    const double from = frameTimer.isActive() ? spring.target() : scrollBar->sliderPosition() + dragRemainder;
    const double target = std::clamp<double>(from + delta, scrollBar->minimum(), scrollBar->maximum());
    dragRemainder = target - qRound(target);

    if (!animated) {
        stop();
        setScrollBarPosition(qRound(target));
        emit scrolled();
    } else if (frameTimer.isActive() || qRound(target) != scrollBar->sliderPosition()) {
        animateTo(target, kDragStiffness);
    }
}

void SmoothScroller::animateTo(double target, double stiffness)
{
    if (!frameTimer.isActive()) {
        lastScrollBarPosition = scrollBar->sliderPosition();
        spring.reset(lastScrollBarPosition);

        const qreal refreshRate = scrollBar->screen()->refreshRate();
        frameTimer.setInterval(std::max(1, static_cast<int>(1000.0 / (refreshRate > 0.0 ? refreshRate : 60.0))));
        frameClock.start();
        frameTimer.start();
    }

    spring.setStiffness(stiffness);
    spring.setTarget(target);
}

void SmoothScroller::startMovement(int from, int distance)
{
    syncWithScrollBar();
    movementStart = from;
    movementDistance = distance;
    movementClock.start();
}

void SmoothScroller::stop()
{
    frameTimer.stop();
    movementClock.invalidate();
}

bool SmoothScroller::isMoving() const
{
    return movementClock.isValid() && movementClock.elapsed() < kMovementMs;
}

int SmoothScroller::nominalPosition() const
{
    const int position = scrollBar->sliderPosition();
    double nominal = position;
    if (isMoving()) {
        nominal = movementStart + movementDistance * (movementClock.nsecsElapsed() / (kMovementMs * 1e6));
    } else if (frameTimer.isActive()) {
        nominal = spring.target();
    } else {
        return position;
    }

    // A layout correction that the spring has not followed yet.
    nominal += position - lastScrollBarPosition;
    return std::clamp(qRound(nominal), scrollBar->minimum(), scrollBar->maximum());
}

void SmoothScroller::syncWithScrollBar()
{
    // The layout moves the scroll bar when it learns the real size of a page.
    // Follow it, otherwise the next step would undo the correction.
    const int position = scrollBar->sliderPosition();
    if (position != lastScrollBarPosition) {
        spring.shift(position - lastScrollBarPosition);
        movementStart += position - lastScrollBarPosition;
        lastScrollBarPosition = position;
    }

    const double target = std::clamp<double>(spring.target(), scrollBar->minimum(), scrollBar->maximum());
    if (target != spring.target()) {
        spring.setTarget(target);
    }
}

void SmoothScroller::setScrollBarPosition(int position)
{
    lastScrollBarPosition = position;
    scrollBar->setSliderPosition(position);
}

void SmoothScroller::step()
{
    syncWithScrollBar();
    spring.advance(frameClock.nsecsElapsed() / 1e9);
    frameClock.restart();

    const bool settled = spring.isSettled();
    if (settled) {
        stop(); // also ends the nominal movement, the page has arrived
    }

    const int position = qRound(settled ? spring.target() : spring.position());
    if (position != lastScrollBarPosition) {
        setScrollBarPosition(position);
        emit scrolled();
    }
}
