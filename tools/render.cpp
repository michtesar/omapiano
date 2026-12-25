// omapiano-render: plays the engine into a WAV file, or times it. Not
// installed; for working on the sounds.
//
//   omapiano-render out.wav <instrument 0-9> <velocity> <note[+note…]:seconds>… [--pedal] [--dry]
//   omapiano-render --bench

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "engine.h"
#include "sounds.h"

namespace {

const char *const names[kInstruments] = {"Piano", "Electric piano", "Organ", "Guitar", "Harp",
                                         "Bass", "Strings", "Brass", "Flute", "Vibraphone"};

double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool load(Engine &engine) {
    const Engine::Loaded loaded = engine.load(sounds::grand(), sounds::others());
    if (!loaded.grand)
        std::fprintf(stderr, "no concert piano at %s; run bin/get-piano\n", sounds::grand().c_str());
    if (!loaded.others)
        std::fprintf(stderr, "no soundfont at %s; install soundfont-fluid\n", sounds::others().c_str());
    return loaded.others || loaded.grand;
}

int bench() {
    double start = seconds();
    {
        Engine engine;
        if (!load(engine))
            return 1;
    }
    std::printf("loading           %6.1f ms\n\n", 1000 * (seconds() - start));
    std::printf("%-16s %12s %12s %14s\n", "", "10 notes", "48 notes", "worst 2.7 ms");
    for (int which = 0; which < kInstruments; ++which) {
        double share[2], worst = 0;
        for (int round = 0; round < 2; ++round) {
            Engine engine;
            load(engine);
            engine.post(Engine::Window, {SoundEvent::Select, 0, float(which)});
            if (which != int(Instrument::Organ))
                engine.post(Engine::Window, {SoundEvent::Pedal, 0, 1.f});
            const int notes = round ? 48 : 10;
            for (int i = 0; i < notes; ++i)
                engine.post(Engine::Window, {SoundEvent::NoteOn, uint8_t(round ? 30 + i : 36 + i * 5), .8f});
            constexpr int frames = 128, blocks = 2 * dsp::kRate / frames;
            float out[frames * 2];
            const double from = seconds();
            for (int i = 0; i < blocks; ++i) {
                const double at = seconds();
                engine.render(out, frames);
                worst = std::max(worst, seconds() - at);
            }
            share[round] = (seconds() - from) / 2.0;
        }
        std::printf("%-16s %11.2f%% %11.2f%% %11.0f us\n", names[which], 100 * share[0], 100 * share[1], 1e6 * worst);
    }
    std::printf("\nPercent of one core. A block of 128 samples has 2667 us to spare.\n");
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && !std::strcmp(argv[1], "--bench"))
        return bench();
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s out.wav <instrument> <velocity> <note[+note]:seconds>... [--pedal] [--dry]\n       %s --bench\n",
                     argv[0], argv[0]);
        return 1;
    }
    Engine engine;
    if (!load(engine))
        return 1;
    engine.post(Engine::Window, {SoundEvent::Select, 0, float(std::atoi(argv[2]))});
    const float velocity = float(std::atof(argv[3]));
    std::vector<float> audio;
    auto play = [&](double length) {
        const size_t from = audio.size(), frames = size_t(length * dsp::kRate);
        audio.resize(from + frames * 2);
        engine.render(audio.data() + from, int(frames));
    };
    for (int i = 4; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--pedal")) { engine.post(Engine::Window, {SoundEvent::Pedal, 0, 1.f}); continue; }
        if (!std::strcmp(argv[i], "--dry")) { engine.post(Engine::Window, {SoundEvent::Room, 0, 0.f}); play(.5); audio.clear(); continue; }
        std::vector<int> notes;
        char *at = argv[i];
        for (;;) {
            notes.push_back(int(std::strtol(at, &at, 10)));
            if (*at != '+')
                break;
            ++at;
        }
        for (int note : notes)
            engine.post(Engine::Window, {SoundEvent::NoteOn, uint8_t(note), velocity});
        play(*at == ':' ? std::atof(at + 1) : 1.0);
        for (int note : notes)
            engine.post(Engine::Window, {SoundEvent::NoteOff, uint8_t(note), 0.f});
    }
    play(2.0);

    std::FILE *file = std::fopen(argv[1], "wb");
    if (!file) {
        std::perror(argv[1]);
        return 1;
    }
    const uint32_t bytes = uint32_t(audio.size() * 4), riff = bytes + 36, sixteen = 16, rate = dsp::kRate, perSecond = rate * 8;
    const uint16_t format = 3, channels = 2, align = 8, bits = 32;
    std::fwrite("RIFF", 1, 4, file); std::fwrite(&riff, 4, 1, file); std::fwrite("WAVEfmt ", 1, 8, file);
    std::fwrite(&sixteen, 4, 1, file); std::fwrite(&format, 2, 1, file); std::fwrite(&channels, 2, 1, file);
    std::fwrite(&rate, 4, 1, file); std::fwrite(&perSecond, 4, 1, file); std::fwrite(&align, 2, 1, file);
    std::fwrite(&bits, 2, 1, file); std::fwrite("data", 1, 4, file); std::fwrite(&bytes, 4, 1, file);
    std::fwrite(audio.data(), 4, audio.size(), file);
    return std::fclose(file) ? 1 : 0;
}
