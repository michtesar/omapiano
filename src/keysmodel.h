#pragma once

#include <QAbstractListModel>
#include <QRectF>
#include <array>

// The 88 keys: where each one lies, whether it is down, and what is written
// on it. Places are fractions of the keyboard's width, so resizing the window
// costs the model nothing, and drawing and touch share the same geometry.
class KeysModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int lowest READ lowest NOTIFY viewChanged)
    Q_PROPERTY(int highest READ highest NOTIFY viewChanged)
    Q_PROPERTY(int whites READ whites NOTIFY viewChanged)

public:
    enum Role { NoteRole = Qt::UserRole + 1, BlackRole, LeftRole, BreadthRole, DownRole, LetterRole };
    static constexpr double kBlackLength = .63;

    explicit KeysModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int lowest() const { return m_lowest; }
    int highest() const { return m_highest; }
    int whites() const;

    void setView(int lowest, int highest);
    void setDown(int note, bool down);
    bool isDown(int note) const { return note >= 0 && note < 128 && m_down[size_t(note)]; }
    QList<int> held() const;
    // The computer key for each note, empty for none.
    void setLetters(const std::array<QString, 128> &letters);

    static bool isBlack(int note);
    Q_INVOKABLE double left(int note) const;
    Q_INVOKABLE double breadth(int note) const;
    // The note under a point given in fractions of the keyboard, or -1.
    int noteAt(double x, double y) const;

signals:
    void viewChanged();

private:
    int m_lowest = 36, m_highest = 84;
    std::array<bool, 128> m_down{};
    std::array<QString, 128> m_letters;
};
