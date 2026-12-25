#include "keysmodel.h"

#include "instruments.h"

namespace {

// White keys below each note of the octave, itself not counted.
constexpr int kWhitesBelow[12] = {0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6};
// Black keys sit off centre between their neighbours, as on a real keyboard.
constexpr double kLean[12] = {0, -.10, 0, .10, 0, 0, -.13, 0, 0, 0, .13, 0};
constexpr double kBlackBreadth = .58;

int whitesBelow(int note) { return 7 * (note / 12) + kWhitesBelow[note % 12]; }

} // namespace

KeysModel::KeysModel(QObject *parent) : QAbstractListModel(parent) {}

bool KeysModel::isBlack(int note) { return (1 << (note % 12)) & 0b010101001010; }

int KeysModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : kHighestNote - kLowestNote + 1; }

QHash<int, QByteArray> KeysModel::roleNames() const {
    return {{NoteRole, "note"}, {BlackRole, "black"}, {LeftRole, "leftEdge"},
            {BreadthRole, "breadth"}, {DownRole, "down"}, {LetterRole, "letter"}};
}

QVariant KeysModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const int note = kLowestNote + index.row();
    switch (role) {
    case NoteRole: return note;
    case BlackRole: return isBlack(note);
    case LeftRole: return left(note);
    case BreadthRole: return breadth(note);
    case DownRole: return m_down[size_t(note)];
    case LetterRole: return m_letters[size_t(note)];
    default: return {};
    }
}

int KeysModel::whites() const { return whitesBelow(m_highest) - whitesBelow(m_lowest) + 1; }

double KeysModel::left(int note) const {
    double place = whitesBelow(note) - whitesBelow(m_lowest);
    if (isBlack(note))
        place += kLean[note % 12] - kBlackBreadth / 2;
    return place / whites();
}

double KeysModel::breadth(int note) const { return (isBlack(note) ? kBlackBreadth : 1.) / whites(); }

int KeysModel::noteAt(double x, double y) const {
    if (x < 0 || x >= 1 || y < 0 || y > 1)
        return -1;
    if (y < kBlackLength)
        for (int note = m_lowest; note <= m_highest; ++note)
            if (isBlack(note) && x >= left(note) && x < left(note) + breadth(note))
                return note;
    for (int note = m_lowest; note <= m_highest; ++note)
        if (!isBlack(note) && x < left(note) + breadth(note))
            return note;
    return m_highest;
}

void KeysModel::setView(int lowest, int highest) {
    if (lowest == m_lowest && highest == m_highest)
        return;
    m_lowest = lowest;
    m_highest = highest;
    emit viewChanged();
    emit dataChanged(index(0), index(rowCount() - 1), {LeftRole, BreadthRole});
}

void KeysModel::setDown(int note, bool down) {
    if (note < kLowestNote || note > kHighestNote || m_down[size_t(note)] == down)
        return;
    m_down[size_t(note)] = down;
    emit dataChanged(index(note - kLowestNote), index(note - kLowestNote), {DownRole});
}

QList<int> KeysModel::held() const {
    QList<int> notes;
    for (int note = kLowestNote; note <= kHighestNote; ++note)
        if (m_down[size_t(note)])
            notes << note;
    return notes;
}

void KeysModel::setLetters(const std::array<QString, 128> &letters) {
    m_letters = letters;
    emit dataChanged(index(0), index(rowCount() - 1), {LetterRole});
}
