#pragma once

#include <QList>
#include <QString>

// The chord a set of held keys makes, or an empty name when it has none.
struct Chord {
    int root = -1;   // 0 is C, 11 is B
    int bass = -1;   // the lowest note, when it isn't the root
    QString quality; // "m7", "sus4", …

    bool valid() const { return root >= 0; }
    static Chord name(QList<int> notes);
};
