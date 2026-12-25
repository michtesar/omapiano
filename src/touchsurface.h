#pragma once

#include <QHash>
#include <QQuickItem>

#include "keysmodel.h"

// Lies over the drawn keys and turns fingers and the mouse into notes. Every
// finger plays on its own, and sliding across the keys plays each in turn.
class TouchSurface : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(KeysModel *keys MEMBER m_keys NOTIFY keysChanged)

public:
    explicit TouchSurface(QQuickItem *parent = nullptr);

signals:
    void pressed(int note, double velocity);
    void released(int note);
    void keysChanged();

protected:
    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;

private:
    static constexpr int kMouse = -1;
    void move(int finger, const QPointF &position);
    void lift(int finger);

    KeysModel *m_keys = nullptr;
    QHash<int, int> m_fingers; // finger to the note under it, or -1
};
