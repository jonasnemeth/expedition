// How far and how smoothly a page scrolls, the same with either engine: what the
// wheel or the fingers do goes in, and pixels to move the page by come out.
#pragma once

#include <QBasicTimer>
#include <QList>
#include <QObject>
#include <QPointF>

class QWheelEvent;

class Scroller : public QObject
{
    Q_OBJECT
  public:
    using QObject::QObject;

    // For an engine that doesn't smooth out a wheel's notches: they come as moved().
    void smoothWheel() { m_smoothsWheel = true; }

    void take(const QWheelEvent* e);
    void stop(); // at once, as when the page goes away

    // For finding out why scrolling isn't smooth: one line for each event and picture.
    static bool logs();
    static double sinceStart(); // milliseconds

  signals:
    // A wheel was turned, and the engine smooths it out by itself.
    void turned(const QPointF& pixels, const QPointF& at, Qt::KeyboardModifiers keys);
    // Fingers on a touchpad, or the page gliding on after them: to be done at once.
    void moved(const QPointF& pixels, const QPointF& at, Qt::KeyboardModifiers keys);

  protected:
    void timerEvent(QTimerEvent* e) override;

  private:
    void glide();
    void stopGliding();
    void easeWheel();
    void moveWhole(const QPointF& at, Qt::KeyboardModifiers keys);

    struct Step
    {
        qint64 when;
        QPointF page;
    };
    QList<Step> m_steps;
    QPointF m_speed; // pixels per millisecond
    QPointF m_at;
    QPointF m_rest;       // parts of a pixel still to go
    qint64 m_glided = 0;  // when the page last glided on
    qint64 m_touched = 0; // when the fingers last moved
    QBasicTimer m_glideTimer;
    bool m_smoothsWheel = false;
    QBasicTimer m_wheelTimer;
    QPointF m_due; // what the wheel asked for and the page hasn't done yet
    Qt::KeyboardModifiers m_wheelKeys;
    QPointF m_carried; // speed left over from the glide a new swipe ended
    qint64 m_carriedAt = 0;
};
