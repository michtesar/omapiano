#pragma once

#include <cmath>
#include <cstdint>

// The few numeric tools every part of the sound engine shares.
namespace dsp {

constexpr int kRate = 48000;
// Everything is computed in blocks this long (0.67 ms). Envelopes, vibrato and
// incoming notes move once per block, the audio inside it is a tight loop.
constexpr int kBlock = 32;
constexpr float kTau = 6.283185307179586f;

// The hot loops are compiled twice, for any x86-64 and for AVX2 with FMA, and
// the loader picks one when the program starts.
#if defined(__x86_64__) && defined(__GNUC__) && !defined(__clang__)
#define OMAPIANO_HOT __attribute__((target_clones("arch=x86-64-v3", "default")))
#else
#define OMAPIANO_HOT
#endif

typedef float v8 __attribute__((vector_size(32), may_alias));

inline float noteFrequency(float note) { return 440.f * std::exp2((note - 69.f) / 12.f); }
inline float cents(float c) { return std::exp2(c / 1200.f); }
inline float decibels(float db) { return std::pow(10.f, db / 20.f); }
// How much of a frequency reaches the ear: the deepest fundamentals mostly don't.
inline float hearing(float f) { return f / std::sqrt(f * f + 110.f * 110.f); }
inline float clamp(float x, float low, float high) { return x < low ? low : x > high ? high : x; }

// The factor per sample that takes a signal down 60 dB in this many seconds.
inline float decayPerSample(float t60) { return std::exp(-6.9077553f / (t60 * kRate)); }
// The share of the way a one-pole smoother goes in one block.
inline float glidePerBlock(float seconds) { return 1.f - std::exp(-float(kBlock) / (seconds * kRate)); }

// xorshift32: cheap, and repeatable so tests hear the same thing twice.
struct Random {
    uint32_t state = 0x9e3779b9;
    uint32_t bits() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    float unit() { return float(bits() >> 8) * (1.f / 16777216.f); }
    float bipolar() { return unit() * 2.f - 1.f; }
};

// Zavalishin's state variable filter: stable while its frequency moves.
struct Filter {
    float g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, s1 = 0, s2 = 0;
    void set(float frequency, float q) {
        g = std::tan(3.14159265f * clamp(frequency, 10.f, kRate * .45f) / kRate);
        k = 1.f / q;
        a1 = 1.f / (1.f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    struct Out { float low, band, high; };
    Out run(float x) {
        const float v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.f * v1 - s1;
        s2 = 2.f * v2 - s2;
        return {v2, v1 * k, x - k * v1 - v2};
    }
    void clear() { s1 = s2 = 0; }
};

// Decaying tails otherwise end in denormal numbers, which x86 handles about a
// hundred times slower than ordinary ones.
class NoDenormals {
public:
#if defined(__x86_64__)
    NoDenormals() : m_saved(__builtin_ia32_stmxcsr()) { __builtin_ia32_ldmxcsr(m_saved | 0x8040); }
    ~NoDenormals() { __builtin_ia32_ldmxcsr(m_saved); }
private:
    unsigned m_saved;
#elif defined(__aarch64__)
    NoDenormals() {
        asm volatile("mrs %0, fpcr" : "=r"(m_saved));
        asm volatile("msr fpcr, %0" :: "r"(m_saved | (uint64_t(1) << 24)));
    }
    ~NoDenormals() { asm volatile("msr fpcr, %0" :: "r"(m_saved)); }
private:
    uint64_t m_saved;
#else
    NoDenormals() {}
#endif
    NoDenormals(const NoDenormals &) = delete;
    NoDenormals &operator=(const NoDenormals &) = delete;
};

} // namespace dsp
