#include "chord.h"

#include <algorithm>

namespace {

struct Shape {
    unsigned notes; // bit n: the note n semitones above the root
    const char *quality;
};

constexpr unsigned bits(std::initializer_list<int> notes) {
    unsigned set = 0;
    for (int n : notes)
        set |= 1u << n;
    return set;
}

// Plainer readings come first: of two that fit equally well, the earlier wins.
const Shape kShapes[] = {
    {bits({0, 4, 7}), ""},           {bits({0, 3, 7}), "m"},          {bits({0, 4, 7, 10}), "7"},
    {bits({0, 3, 7, 10}), "m7"},     {bits({0, 4, 7, 11}), "maj7"},   {bits({0, 3, 6}), "dim"},
    {bits({0, 4, 8}), "aug"},        {bits({0, 5, 7}), "sus4"},       {bits({0, 2, 7}), "sus2"},
    {bits({0, 3, 6, 9}), "dim7"},    {bits({0, 3, 6, 10}), "m7♭5"},   {bits({0, 4, 7, 9}), "6"},
    {bits({0, 3, 7, 9}), "m6"},      {bits({0, 3, 7, 11}), "m(maj7)"},{bits({0, 5, 7, 10}), "7sus4"},
    {bits({0, 2, 4, 7}), "add9"},    {bits({0, 2, 3, 7}), "m(add9)"}, {bits({0, 2, 4, 7, 10}), "9"},
    {bits({0, 2, 3, 7, 10}), "m9"},  {bits({0, 2, 4, 7, 11}), "maj9"},{bits({0, 1, 4, 7, 10}), "7♭9"},
    {bits({0, 3, 4, 7, 10}), "7♯9"}, {bits({0, 4, 8, 10}), "7♯5"},    {bits({0, 4, 6, 10}), "7♭5"},
    {bits({0, 2, 4, 7, 9}), "6/9"},  {bits({0, 2, 5, 7, 10}), "9sus4"},{bits({0, 2, 3, 5, 7, 10}), "m11"},
    {bits({0, 2, 4, 7, 9, 10}), "13"},
    // Seventh chords are often played without their fifth.
    {bits({0, 4, 10}), "7"},         {bits({0, 3, 10}), "m7"},        {bits({0, 4, 11}), "maj7"},
    {bits({0, 2, 4, 10}), "9"},      {bits({0, 2, 3, 10}), "m9"},     {bits({0, 2, 4, 11}), "maj9"},
    {bits({0, 7}), "5"},
};

} // namespace

Chord Chord::name(QList<int> notes) {
    if (notes.isEmpty())
        return {};
    std::sort(notes.begin(), notes.end());
    unsigned set = 0;
    for (int note : notes)
        set |= 1u << (note % 12);
    const int lowest = notes.first() % 12;

    // The bass note names the chord when it can, then any other note over it.
    for (int step = 0; step < 12; ++step) {
        const int root = (lowest + step) % 12;
        if (!(set & (1u << root)))
            continue;
        const unsigned above = ((set >> root) | (set << (12 - root))) & 0xfff;
        for (const Shape &shape : kShapes) {
            if (shape.notes != above)
                continue;
            // A bare fifth upside down is a fourth, and nobody calls it a chord.
            if (step && above == bits({0, 7}))
                continue;
            // C6 with A in the bass is plain Am7, which its own turn finds.
            return {root, step ? lowest : -1, QString::fromUtf8(shape.quality)};
        }
    }
    return {};
}
