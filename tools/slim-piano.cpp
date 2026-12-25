// slim-piano: makes the Salamander Grand Piano small enough to keep in memory.
//
//   slim-piano <in.sf2> <out.sf2>
//
// The original has 16 recordings of each key at different strengths, most of
// them longer than anyone holds a note. This keeps every other strength, cuts
// each recording where it has faded out, and softens the synth's own volume
// curve, because the recordings already get quieter by themselves.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

struct Zone { int keyLow, keyHigh, velocityLow, velocityHigh, sample; std::map<int, int> rest; };
struct Sample { char name[21]; uint32_t start, end, rate; uint8_t key; int8_t tune; std::vector<int16_t> audio; };

template <typename T> T get(const std::vector<char> &bytes, size_t at) {
    T value;
    if (at + sizeof value > bytes.size()) {
        std::fprintf(stderr, "slim-piano: the file ends too soon\n");
        std::exit(1);
    }
    std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
}
template <typename T> void put(std::string &out, T value) { out.append(reinterpret_cast<const char *>(&value), sizeof value); }
void put(std::string &out, const char *name) {
    char field[20] = {};
    std::memcpy(field, name, std::min<size_t>(std::strlen(name), 19));
    out.append(field, 20);
}
std::string chunk(const char *id, std::string body) {
    std::string out(id, 4);
    put(out, uint32_t(body.size()));
    if (body.size() % 2)
        body += '\0';
    return out + body;
}
std::string text(const char *id, std::string value) {
    value.append(value.size() % 2 ? 1 : 2, '\0');
    return chunk(id, value);
}

// Drops the silence before the hammer lands, up to 25 ms of it, so that a key
// answers at once.
void trimStart(std::vector<int16_t> &left, std::vector<int16_t> &right) {
    int peak = 0;
    for (size_t i = 0; i < std::min<size_t>(left.size(), 9600); ++i)
        peak = std::max({peak, std::abs(int(left[i])), std::abs(int(right[i]))});
    size_t start = 0;
    while (start < 1200 && std::abs(int(left[start])) < peak / 40 && std::abs(int(right[start])) < peak / 40)
        ++start;
    start -= std::min<size_t>(start, 72);
    for (auto *side : {&left, &right}) {
        side->erase(side->begin(), side->begin() + std::ptrdiff_t(start));
        for (int i = 0; i < 48; ++i)
            (*side)[size_t(i)] = int16_t((*side)[size_t(i)] * i / 48);
    }
}

// Where the last sound louder than about -72 dB is, plus a short fade.
void trim(std::vector<int16_t> &left, std::vector<int16_t> &right) {
    constexpr size_t window = 2400, fade = 24000;
    const size_t size = std::min(left.size(), right.size());
    size_t end = 0;
    for (size_t at = 0; at + window <= size; at += window) {
        double sum = 0;
        for (size_t i = at; i < at + window; ++i)
            sum += double(left[i]) * left[i] + double(right[i]) * right[i];
        if (std::sqrt(sum / (2 * window)) > 8.)
            end = at + window;
    }
    // Sixteen seconds is as long as a note needs, even in the bass.
    end = std::min({size, end + fade, size_t(14 * 48000)});
    for (auto *side : {&left, &right}) {
        side->resize(end);
        const size_t length = std::min(end, fade);
        for (size_t i = 0; i < length; ++i) {
            const double x = double(i) / double(length);
            int16_t &value = (*side)[end - 1 - i];
            value = int16_t(std::lround(value * x * x * (3 - 2 * x)));
        }
    }
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: slim-piano <in.sf2> <out.sf2>\n");
        return 1;
    }
    std::ifstream in(argv[1], std::ios::binary);
    char riff[12];
    if (!in.read(riff, 12) || std::memcmp(riff, "RIFF", 4) || std::memcmp(riff + 8, "sfbk", 4)) {
        std::fprintf(stderr, "slim-piano: %s is not a SoundFont\n", argv[1]);
        return 1;
    }
    // Note where the audio is and read the small tables.
    std::streamoff audio = 0;
    std::map<std::string, std::vector<char>> tables;
    char head[8];
    while (in.read(head, 8)) {
        uint32_t size;
        std::memcpy(&size, head + 4, 4);
        const std::string id(head, 4);
        if (id == "LIST") {
            in.seekg(4, std::ios::cur);
            continue;
        }
        if (id == "smpl")
            audio = in.tellg();
        else if (size < (1u << 24)) {
            const auto at = in.tellg();
            tables[id].resize(size);
            in.read(tables[id].data(), size);
            in.seekg(at);
        }
        in.seekg(size + size % 2, std::ios::cur);
    }
    in.clear();
    const auto &bags = tables["ibag"], &generators = tables["igen"], &headers = tables["shdr"];
    if (!audio || bags.size() < 8 || generators.empty() || headers.size() < 92) {
        std::fprintf(stderr, "slim-piano: %s has no instrument in it\n", argv[1]);
        return 1;
    }

    std::vector<Zone> zones;
    for (size_t bag = 0; bag + 1 < bags.size() / 4; ++bag) {
        Zone zone{0, 127, 0, 127, -1, {}};
        const size_t to = get<uint16_t>(bags, bag * 4 + 4);
        for (size_t g = get<uint16_t>(bags, bag * 4); g < to; ++g) {
            const int kind = get<uint16_t>(generators, g * 4), value = get<int16_t>(generators, g * 4 + 2);
            if (kind == 43) { zone.keyLow = value & 255; zone.keyHigh = value >> 8; }
            else if (kind == 44) { zone.velocityLow = value & 255; zone.velocityHigh = value >> 8; }
            else if (kind == 53) zone.sample = uint16_t(value);
            else zone.rest[kind] = value;
        }
        if (zone.sample >= 0)
            zones.push_back(zone);
    }
    // Left and right follow each other. Group the pairs by key, softest first.
    std::map<int, std::vector<std::pair<Zone, Zone>>> keys;
    for (size_t i = 0; i + 1 < zones.size(); i += 2)
        keys[zones[i].keyLow].push_back({zones[i], zones[i + 1]});

    std::string smpl, shdr, igen, ibag, imod;
    uint16_t count = 0, generatorCount = 0;
    auto generator = [&](int kind, int value) { put(igen, uint16_t(kind)); put(igen, int16_t(value)); ++generatorCount; };

    // A zone without a sample speaks for all the others. Its modulator takes
    // the place of the standard one from velocity to volume, at a third.
    put(ibag, uint16_t(0)); put(ibag, uint16_t(0));
    put(imod, uint16_t(0x0502)); put(imod, uint16_t(48)); put(imod, int16_t(320)); put(imod, uint16_t(0)); put(imod, uint16_t(0));

    for (auto &[key, layers] : keys) {
        std::sort(layers.begin(), layers.end(), [](const auto &a, const auto &b) { return a.first.velocityLow < b.first.velocityLow; });
        for (size_t i = 1; i < layers.size(); i += 2) {
            const int low = i == 1 ? 0 : layers[i - 1].first.velocityLow;
            const int high = i + 2 >= layers.size() ? 127 : layers[i].first.velocityHigh;
            Sample pair[2];
            Zone sides[2] = {layers[i].first, layers[i].second};
            for (int side = 0; side < 2; ++side) {
                const size_t at = size_t(sides[side].sample) * 46;
                Sample &sample = pair[side];
                std::memcpy(sample.name, headers.data() + at, 20);
                sample.name[20] = 0;
                sample.start = get<uint32_t>(headers, at + 20);
                sample.end = get<uint32_t>(headers, at + 24);
                sample.rate = get<uint32_t>(headers, at + 36);
                sample.key = get<uint8_t>(headers, at + 40);
                sample.tune = get<int8_t>(headers, at + 41);
                sample.audio.resize(sample.end - sample.start);
                in.seekg(audio + std::streamoff(sample.start) * 2);
                if (!in.read(reinterpret_cast<char *>(sample.audio.data()), std::streamsize(sample.audio.size() * 2))) {
                    std::fprintf(stderr, "slim-piano: can't read %s\n", sample.name);
                    return 1;
                }
            }
            trimStart(pair[0].audio, pair[1].audio);
            trim(pair[0].audio, pair[1].audio);
            for (int side = 0; side < 2; ++side) {
                const Sample &sample = pair[side];
                const uint32_t start = uint32_t(smpl.size() / 2), end = start + uint32_t(sample.audio.size());
                smpl.append(reinterpret_cast<const char *>(sample.audio.data()), sample.audio.size() * 2);
                smpl.append(92, '\0'); // the format asks for 46 silent samples between recordings
                put(shdr, sample.name);
                put(shdr, start); put(shdr, end); put(shdr, start + 8); put(shdr, end - 8);
                put(shdr, sample.rate); put(shdr, sample.key); put(shdr, sample.tune);
                put(shdr, uint16_t(count ^ 1)); put(shdr, uint16_t(side ? 2 : 4));
                put(ibag, generatorCount); put(ibag, uint16_t(1));
                generator(43, sides[side].keyLow | sides[side].keyHigh << 8);
                generator(44, low | high << 8);
                for (const auto &[kind, value] : sides[side].rest)
                    generator(kind, value);
                generator(53, count++);
            }
        }
    }
    put(ibag, generatorCount); put(ibag, uint16_t(1));
    generator(0, 0);
    imod.append(10, '\0');
    put(shdr, "EOS"); shdr.append(26, '\0');

    std::string phdr, pbag, pgen, inst;
    auto preset = [&](const char *name, uint16_t bag) { put(phdr, name); put(phdr, uint16_t(0)); put(phdr, uint16_t(0)); put(phdr, bag); phdr.append(12, '\0'); };
    preset("Salamander Grand", 0); preset("EOP", 1);
    put(pbag, uint16_t(0)); put(pbag, uint16_t(0)); put(pbag, uint16_t(1)); put(pbag, uint16_t(0));
    put(pgen, uint16_t(41)); put(pgen, uint16_t(0)); pgen.append(4, '\0');
    put(inst, "Salamander Grand"); put(inst, uint16_t(0));
    put(inst, "EOI"); put(inst, uint16_t(ibag.size() / 4 - 1));

    std::string version;
    put(version, uint16_t(2)); put(version, uint16_t(1));
    const std::string info = "INFO" + chunk("ifil", version) + text("isng", "EMU8000") + text("INAM", "Salamander Grand Piano, slimmed")
        + text("IENG", "Alexander Holm") + text("ICOP", "CC-BY 3.0, http://creativecommons.org/licenses/by/3.0/")
        + text("ICMT", "Recorded by Alexander Holm, made a SoundFont by FreePats (roberto@zenvoid.org), "
                       "then shortened to 8 strengths and 14 seconds by Omapiano.");
    const std::string data = "sdta" + chunk("smpl", smpl);
    const std::string tablesOut = "pdta" + chunk("phdr", phdr) + chunk("pbag", pbag) + chunk("pmod", std::string(10, '\0'))
        + chunk("pgen", pgen) + chunk("inst", inst) + chunk("ibag", ibag) + chunk("imod", imod) + chunk("igen", igen) + chunk("shdr", shdr);
    const std::string body = "sfbk" + chunk("LIST", info) + chunk("LIST", data) + chunk("LIST", tablesOut);
    std::ofstream out(argv[2], std::ios::binary);
    const std::string all = chunk("RIFF", body);
    out.write(all.data(), std::streamsize(all.size()));
    out.close();
    if (!out) {
        std::fprintf(stderr, "slim-piano: can't write %s\n", argv[2]);
        return 1;
    }
    std::printf("%s: %d recordings, %zu MB\n", argv[2], int(count), all.size() / 1000000);
    return 0;
}
