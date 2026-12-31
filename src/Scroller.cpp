#include "Scroller.h"

#include "Settings.h"

#include <QTimerEvent>
#include <QWheelEvent>
#include <chrono>
#include <cmath>
#include <cstdio>

// Distances as in Firefox: four pixels for each one the fingers move, and three
// lines, doubled, for each notch of a wheel. The user can have more or less of it.
static constexpr double touchpadGain = 4;
static constexpr double notchPixels = 111;
static constexpr int paceWindowMs = 50;

// Wayland says when the fingers leave the touchpad and nothing more. On a Mac the
// page glides on from there, by this much less for each millisecond, as in Firefox.
static constexpr double slowing = 0.998;
static constexpr double slowest = 0.02;
static constexpr double fastest = 20;
static constexpr double leastToCarry = 0.3;
static constexpr int pauseMs = 50;
static constexpr int glideStepMs = 8;

// A wheel's notch: this much of what's left is still left a millisecond later.
static constexpr double easing = 0.978;

static double gainAsAsked()
{
    return qBound(25, Settings::number("ScrollSpeed"), 400) / 100.0;
}

static double exactNow()
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static qint64 now()
{
    return qint64(exactNow());
}

bool Scroller::logs()
{
    static const bool on = qEnvironmentVariableIsSet("EXPEDITION_SCROLL_LOG");
    return on;
}

double Scroller::sinceStart()
{
    static const double start = exactNow();
    return exactNow() - start;
}

void Scroller::take(const QWheelEvent* e)
{
    if (logs())
        fprintf(stderr, "E %.1f at %llu phase %d finger %d %d angle %d\n", sinceStart(),
            (unsigned long long)e->timestamp(), int(e->phase()), e->pixelDelta().x(), e->pixelDelta().y(),
            e->angleDelta().y());
    if (e->pixelDelta().isNull() && e->angleDelta().isNull())
    {
        if (e->phase() == Qt::ScrollEnd)
            glide();
        else
            stopGliding(); // fingers put down stop the page
        return;
    }
    if (e->phase() == Qt::NoScrollPhase || e->pixelDelta().isNull())
    {
        m_glideTimer.stop();
        const QPointF pixels =
            QPointF(e->angleDelta()) / QWheelEvent::DefaultDeltasPerStep * notchPixels * gainAsAsked();
        if (!m_smoothsWheel)
        {
            emit turned(pixels, e->position(), e->modifiers());
            return;
        }
        // The other way round: what was still to come no longer counts.
        m_due = QPointF::dotProduct(m_due, pixels) < 0 ? pixels : m_due + pixels;
        m_at = e->position();
        m_wheelKeys = e->modifiers();
        if (!m_wheelTimer.isActive())
        {
            m_rest = QPointF();
            m_glided = now();
            m_wheelTimer.start(glideStepMs, Qt::PreciseTimer, this);
        }
        return;
    }
    m_wheelTimer.stop();
    m_due = QPointF();
    const qint64 when = e->timestamp() > 0 ? qint64(e->timestamp()) : now();
    if (e->phase() == Qt::ScrollBegin || m_glideTimer.isActive())
    {
        stopGliding();
        m_steps.clear();
        m_rest = QPointF();
    }
    const QPointF page = QPointF(e->pixelDelta()) * touchpadGain * gainAsAsked();
    m_steps << Step{when, page};
    while (m_steps.size() > 2 && when - m_steps.first().when > paceWindowMs)
        m_steps.removeFirst();
    m_rest += page;
    moveWhole(e->position(), e->modifiers());
    m_at = e->position();
    m_touched = now();
    if (e->phase() == Qt::ScrollEnd)
        glide();
}

void Scroller::moveWhole(const QPointF& at, Qt::KeyboardModifiers keys)
{
    const QPointF whole(std::trunc(m_rest.x()), std::trunc(m_rest.y()));
    if (whole.isNull())
        return;
    m_rest -= whole;
    emit moved(whole, at, keys);
}

void Scroller::stop()
{
    m_glideTimer.stop();
    m_wheelTimer.stop();
    m_due = QPointF();
}

void Scroller::stopGliding()
{
    // What's left of the speed, for a swipe that follows right away.
    m_carried = m_glideTimer.isActive() ? m_speed : QPointF();
    m_carriedAt = now();
    m_glideTimer.stop();
}

void Scroller::glide()
{
    const qint64 at = now();
    const qint64 idle = at - m_touched;
    if (m_steps.size() < 3 || idle > pauseMs)
    {
        m_steps.clear();
        return; // a touch only, or the fingers had stopped before they left
    }
    // On from the speed the page had last, never faster: fingers slow down before
    // they leave, and speeding up again then looks like a jolt. So it's the lesser
    // of the speed over the last steps and that of the very last ones, with the
    // time since then counted in.
    const auto lately = [this, idle](qsizetype steps) {
        const qsizetype first = qMax<qsizetype>(0, m_steps.size() - 1 - steps);
        QPointF way;
        for (qsizetype i = first + 1; i < m_steps.size(); ++i)
            way += m_steps[i].page;
        return way / double(qMax<qint64>(1, m_steps.last().when - m_steps[first].when + idle));
    };
    const auto length = [](const QPointF& p) { return std::hypot(p.x(), p.y()); };
    m_speed = lately(m_steps.size());
    if (const QPointF last = lately(2); length(last) < length(m_speed))
        m_speed = last;
    // Fingers that rested for a moment have as good as stopped the page.
    static constexpr double restMs = 16;
    m_speed *= qBound(0.0, 1 - (double(idle) - restMs) / (pauseMs - restMs), 1.0);
    // Swipe after swipe adds up, as on a Mac.
    static constexpr int followsMs = 400;
    if (length(m_speed) > leastToCarry && at - m_carriedAt < followsMs && QPointF::dotProduct(m_carried, m_speed) > 0)
        m_speed += m_carried;
    m_carried = QPointF();
    if (logs())
        fprintf(stderr, "G %.1f speed %.2f, idle %lld\n", sinceStart(), length(m_speed), (long long)idle);
    m_steps.clear();
    m_speed = QPointF(qBound(-fastest, m_speed.x(), fastest), qBound(-fastest, m_speed.y(), fastest));
    // Going down a page is never quite straight; the lesser direction is let go.
    if (std::abs(m_speed.x()) < std::abs(m_speed.y()) / 2)
        m_speed.setX(0);
    else if (std::abs(m_speed.y()) < std::abs(m_speed.x()) / 2)
        m_speed.setY(0);
    m_rest = QPointF();
    m_glided = at;
    m_glideTimer.start(glideStepMs, Qt::PreciseTimer, this);
}

void Scroller::easeWheel()
{
    const qint64 at = now();
    const double kept = std::pow(easing, double(at - m_glided));
    m_glided = at;
    m_rest += m_due * (1 - kept);
    m_due *= kept;
    // The last part of a pixel would take as long as all of the rest.
    if (std::hypot(m_due.x(), m_due.y()) < 1)
    {
        m_rest += m_due;
        m_rest = QPointF(std::round(m_rest.x()), std::round(m_rest.y()));
        m_due = QPointF();
        m_wheelTimer.stop();
    }
    moveWhole(m_at, m_wheelKeys);
}

void Scroller::timerEvent(QTimerEvent* e)
{
    if (e->timerId() == m_wheelTimer.timerId())
    {
        easeWheel();
        return;
    }
    if (e->timerId() != m_glideTimer.timerId())
    {
        QObject::timerEvent(e);
        return;
    }
    const qint64 at = now();
    const double ms = double(at - m_glided);
    m_glided = at;
    // The way gone while the speed falls: its sum over these milliseconds.
    const double kept = std::pow(slowing, ms);
    m_rest += m_speed * (1 - kept) / -std::log(slowing);
    m_speed *= kept;
    moveWhole(m_at, Qt::NoModifier);
    if (std::hypot(m_speed.x(), m_speed.y()) < slowest)
        m_glideTimer.stop();
}
