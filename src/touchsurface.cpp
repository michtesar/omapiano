#include "touchsurface.h"

#include <algorithm>

TouchSurface::TouchSurface(QQuickItem *parent) : QQuickItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptTouchEvents(true);
    setKeepMouseGrab(true);
    setKeepTouchGrab(true);
}

void TouchSurface::move(int finger, const QPointF &position) {
    if (!m_keys || width() <= 0 || height() <= 0)
        return;
    const double x = position.x() / width(), y = position.y() / height();
    // A finger that slides off the near edge still holds its key.
    const int note = m_keys->noteAt(x, std::min(y, 1.)), before = m_fingers.value(finger, -1);
    m_fingers.insert(finger, note);
    if (note == before)
        return;
    if (before >= 0)
        emit released(before);
    if (note >= 0) {
        // A key is a lever: near its front edge it gives more. So it plays
        // louder there and softer towards the back.
        const double length = KeysModel::isBlack(note) ? KeysModel::kBlackLength : 1.;
        emit pressed(note, .42 + .5 * std::clamp(y / length, 0., 1.));
    }
}

void TouchSurface::lift(int finger) {
    if (const int note = m_fingers.contains(finger) ? m_fingers.take(finger) : -1; note >= 0)
        emit released(note);
}

void TouchSurface::touchEvent(QTouchEvent *event) {
    if (event->type() == QEvent::TouchCancel) {
        touchUngrabEvent();
        return;
    }
    for (const QEventPoint &point : event->points()) {
        if (point.state() == QEventPoint::Released)
            lift(point.id());
        else if (point.state() != QEventPoint::Stationary)
            move(point.id(), point.position());
    }
    event->accept();
}

void TouchSurface::touchUngrabEvent() {
    const auto fingers = m_fingers.keys();
    for (int finger : fingers)
        if (finger != kMouse)
            lift(finger);
}

void TouchSurface::mousePressEvent(QMouseEvent *event) { move(kMouse, event->position()); }
void TouchSurface::mouseMoveEvent(QMouseEvent *event) { move(kMouse, event->position()); }
void TouchSurface::mouseReleaseEvent(QMouseEvent *) { lift(kMouse); }
void TouchSurface::mouseUngrabEvent() { lift(kMouse); }
