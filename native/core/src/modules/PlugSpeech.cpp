// ROBOT TALK: a voice made from scratch. A buzz (the vocal cords) and noise (the breath) run through five resonances in a row
// (the mouth), and a second noise with its own colour makes the s, f and t. A word is a row of speech sounds; each says where the
// resonances go and how much buzz and noise there is, and everything glides from one to the next.
#include "PlugDsp.h"

#include <cstring>
#include <string_view>

namespace phase
{
using namespace plugdsp;

namespace
{
struct Sound
{
    const char* id;
    float f1, f2, f3;       // the resonances, Hz (0: those of the sound that follows)
    float buzz, breath;     // through the mouth
    float hiss, hissHz, hissQ; // the second noise
    int ms;
    char kind;              // v vowel, c other, n through the nose, p a closed mouth and then a burst
};
constexpr Sound kSounds[] = {
    { "iy", 280, 2250, 2950, 1, 0, 0, 0, 1, 130, 'v' },    { "ih", 400, 1950, 2550, 1, 0, 0, 0, 1, 95, 'v' },
    { "eh", 550, 1800, 2500, 1, 0, 0, 0, 1, 110, 'v' },    { "ae", 690, 1700, 2450, 1, 0, 0, 0, 1, 140, 'v' },
    { "aa", 730, 1100, 2450, 1, 0, 0, 0, 1, 150, 'v' },    { "ao", 580, 860, 2450, 1, 0, 0, 0, 1, 150, 'v' },
    { "uh", 450, 1050, 2300, 1, 0, 0, 0, 1, 95, 'v' },     { "uw", 310, 900, 2250, 1, 0, 0, 0, 1, 140, 'v' },
    { "ah", 630, 1200, 2450, 1, 0, 0, 0, 1, 100, 'v' },    { "ax", 500, 1450, 2500, 0.8f, 0, 0, 0, 1, 60, 'v' },
    { "oh", 540, 1050, 2350, 1, 0, 0, 0, 1, 120, 'v' },   { "ow", 380, 860, 2250, 0.85f, 0, 0, 0, 1, 90, 'v' },  // (the two halves of "go")
    { "rr", 460, 1230, 1580, 0.9f, 0, 0, 0, 1, 100, 'v' }, // (the end of "four")
    { "er", 480, 1330, 1680, 1, 0, 0, 0, 1, 130, 'v' },
    { "w", 300, 640, 2200, 0.7f, 0, 0, 0, 1, 65, 'c' },    { "y", 270, 2250, 3000, 0.7f, 0, 0, 0, 1, 60, 'c' },
    { "r", 320, 1100, 1420, 0.85f, 0, 0, 0, 1, 95, 'c' },  { "l", 340, 1000, 2900, 0.7f, 0, 0, 0, 1, 70, 'c' },
    { "m", 250, 1100, 2150, 0.6f, 0, 0, 0, 1, 90, 'n' },   { "n", 250, 1700, 2650, 0.6f, 0, 0, 0, 1, 90, 'n' },
    { "ng", 250, 2150, 2650, 0.6f, 0, 0, 0, 1, 95, 'n' },
    { "hh", 0, 0, 0, 0, 0.55f, 0, 0, 1, 70, 'c' },
    { "s", 320, 1700, 2600, 0, 0, 0.5f, 6300, 1.6f, 115, 'c' },  { "sh", 320, 1900, 2600, 0, 0, 0.55f, 2900, 1.8f, 115, 'c' },
    { "f", 320, 1100, 2100, 0, 0.05f, 0.14f, 5000, 0.5f, 100, 'c' }, { "th", 320, 1400, 2500, 0, 0.05f, 0.12f, 6000, 0.6f, 90, 'c' },
    { "zh", 300, 1900, 2600, 0.45f, 0, 0.3f, 2900, 1.8f, 80, 'c' },
    { "z", 300, 1700, 2600, 0.4f, 0, 0.3f, 6300, 1.6f, 85, 'c' }, { "v", 280, 1150, 2150, 0.4f, 0, 0.13f, 5000, 0.5f, 80, 'c' },
    { "dh", 290, 1300, 2500, 0.45f, 0, 0.06f, 5000, 0.5f, 60, 'c' },
    { "p", 250, 900, 2200, 0, 0.4f, 0.25f, 900, 0.8f, 105, 'p' },  { "t", 300, 1750, 2650, 0, 0.3f, 0.6f, 4600, 1.0f, 100, 'p' },
    { "k", 300, 2050, 2350, 0, 0.4f, 0.75f, 2200, 2.2f, 115, 'p' }, { "b", 220, 900, 2200, 0.25f, 0, 0.16f, 800, 0.8f, 70, 'p' },
    { "d", 250, 1750, 2650, 0.25f, 0, 0.28f, 4200, 1.0f, 65, 'p' }, { "g", 250, 1950, 2350, 0.25f, 0, 0.25f, 1900, 1.6f, 70, 'p' },
    { "ch", 320, 1900, 2600, 0, 0, 0.6f, 3000, 1.6f, 135, 'p' },   { "jh", 280, 1900, 2600, 0.3f, 0, 0.4f, 2900, 1.6f, 95, 'p' },
};
/** The words, in the order of the module's selects (moduleSpecs.ts has the same list). ' marks the sound that a held word stays on. */
struct Word { const char* text; const char* sounds; };
constexpr Word kWords[] = {
    { "one", "w 'ah n" }, { "two", "t 'uw" }, { "three", "th r 'iy" }, { "four", "f 'ao rr" }, { "five", "f 'aa iy v" }, { "six", "s 'ih k s" },
    { "seven", "s 'eh v ax n" }, { "eight", "'eh iy t" }, { "yes", "y 'eh s" }, { "no", "n 'oh ow" }, { "go", "g 'oh ow" }, { "stop", "s t 'aa p" },
    { "hello", "hh ax l 'oh ow" }, { "we", "w 'iy" }, { "you", "y 'uw" }, { "are", "'aa rr" }, { "the", "dh 'ax" }, { "and", "'ae n d" },
    { "robot", "r 'oh ow b aa t" }, { "machine", "m ax sh 'iy n" }, { "human", "hh y 'uw m ax n" }, { "computer", "k ax m p y 'uw t er" },
    { "music", "m y 'uw z ih k" }, { "dance", "d 'ae n s" }, { "move", "m 'uw v" }, { "rhythm", "r 'ih dh ax m" }, { "sound", "s 'aa uw n d" },
    { "body", "b 'aa d iy" }, { "electric", "ih l 'eh k t r ih k" }, { "energy", "'eh n er jh iy" }, { "system", "s 'ih s t ax m" },
    { "future", "f y 'uw ch er" }, { "night", "n 'aa iy t" }, { "light", "l 'aa iy t" }, { "time", "t 'aa iy m" }, { "space", "s p 'eh iy s" },
};
constexpr int kWordCount = (int) std::size(kWords), kMostSounds = 16;

struct Spoken { const Sound* s[kMostSounds] {}; int n = 0, held = 0; };
Spoken spell(int word) noexcept
{
    Spoken w;
    std::string_view rest = kWords[std::clamp(word, 0, kWordCount - 1)].sounds;
    while (! rest.empty() && w.n < kMostSounds)
    {
        const size_t end = std::min(rest.find(' '), rest.size());
        std::string_view id = rest.substr(0, end);
        rest.remove_prefix(std::min(end + 1, rest.size()));
        if (id.front() == '\'') id.remove_prefix(1), w.held = w.n;
        for (const Sound& s : kSounds) if (id == s.id) { w.s[w.n++] = &s; break; }
    }
    return w;
}

Spoken spell(const SpokenText& text, int word) noexcept
{
    Spoken w;
    for (int at = text.start[(size_t) word]; text.bytes[(size_t) at] && w.n < kMostSounds; ++at)
    {
        const uint8_t b = text.bytes[(size_t) at];
        if (b & 128) w.held = w.n;
        w.s[w.n++] = &kSounds[(b & 127) - 1];
    }
    return w;
}

/** Two poles, the same loudness at 0 Hz whatever the frequency (so that five in a row keep the balance of a mouth). */
struct Resonance
{
    double a = 0, b = 0, c = 0, y1 = 0, y2 = 0;
    void set(double f, double width, double sr) noexcept
    {
        const double r = std::exp(-std::numbers::pi * width / sr);
        c = -r * r, b = 2 * r * std::cos(kTau * std::min(f, sr * 0.45) / sr), a = 1 - b - c;
    }
    double run(double x) noexcept
    {
        const double y = a * x + b * y1 + c * y2;
        y2 = y1, y1 = y;
        return y;
    }
};

class RobotTalk final : public PlugState
{
    struct Pitch { double midi = 45; bool started = false; } note;
    Spoken word;
    int at = -1, slot = 0;   // the sound that is spoken (-1: silence) and the next of the four words
    double left = 0, length = 1; // seconds of it still to come, and all of them
    double until = -1e300;
    struct Mouth { double f1 = 500, f2 = 1500, f3 = 2500, buzz = 0, breath = 0, hiss = 0, hissHz = 5000, hissQ = 1; } now, to;
    double ph = 0, lip = 0, soft = 0, phrase = 0, nose = 0;
    bool fresh = false; // a word begins: the mouth is where its first sound wants it
    Resonance res[5];
    Svf fric;

    void onStart(double) noexcept override { slot = 0; }
    void onStop() noexcept override { at = -1, until = -1e300; }

    void enter(int k, double speed) noexcept
    {
        at = k;
        length = left = word.s[k]->ms * 0.001 / speed;
    }
    /** Where the mouth goes at this moment of the sound. */
    void aim() noexcept
    {
        if (at < 0) { to.buzz = to.breath = to.hiss = 0; return; }
        const Sound& s = *word.s[at];
        const Sound& shape = s.f1 > 0 || at + 1 >= word.n ? s : *word.s[at + 1];
        if (shape.f1 > 0) to.f1 = shape.f1, to.f2 = shape.f2, to.f3 = shape.f3;
        to.buzz = s.buzz, to.breath = s.breath, to.hiss = s.hiss;
        if (s.hiss > 0) to.hissHz = s.hissHz, to.hissQ = s.hissQ;
        if (s.kind != 'p') return;
        const double gone = 1 - left / length; // closed for half of it, then the burst, then breath until the next sound
        const bool affricate = s.ms > 90 && s.breath == 0;
        if (gone < (affricate ? 0.4 : 0.52)) to.breath = to.hiss = 0;
        else if (! affricate && gone > 0.68) to.hiss = 0;
        else to.breath = 0, to.buzz = 0;
    }

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        // word1..word4, order (next / random / first), speed, size, lilt, breath, soft, tune, hold, level
        const auto& v = p.v;
        const double sr = io.grid->sr, speed = std::clamp((double) v[5], 0.4, 2.5);
        const bool sayCable = p.patched & 2;
        const double slide = 1 - std::exp(-16 * speed / (0.016 * sr)), snap = 1 - std::exp(-16 / (0.005 * sr)), quick = 1 - std::exp(-1 / (0.004 * sr)), swell = 1 - std::exp(-1 / (0.010 * sr));
        for (int i = 0; i < io.n; ++i)
        {
            const int64_t f = io.f0 + i;
            const double t = io.grid->at(f);
            Event e;
            bool say = false;
            while (due(t, e))
            {
                if (e.port == 0) note = { e.midi, true };
                if (e.port == 1 || ! sayCable) say = true, until = e.time + std::max(0.005, e.dur);
            }
            if (say)
            {
                const int words = p.text ? p.text->words : 4; // a typed text, or the four words of the knobs
                int k = slot % words;
                if (io.cv[0]) k = std::clamp((int) (cvAt(io, 0, i) * (float) words), 0, words - 1); // WORD CV picks
                else if (v[4] > 1.5) k = 0;
                else if (v[4] > 0.5) k = std::min(words - 1, (int) (unit() * words));
                slot = (k + 1) % words;
                word = p.text ? spell(*p.text, k) : spell((int) v[(size_t) k]);
                phrase = 1;
                fresh = at < 0 || now.buzz + now.breath + now.hiss < 0.05;
                enter(0, speed);
            }
            if (at >= 0)
            {
                const bool wait = v[11] > 0.5 && at == word.held && left < 0.5 * length && t < until - 0.06; // HOLD: the vowel lasts as long as the note
                if (! wait && (left -= 1 / sr) <= 0)
                {
                    if (at + 1 < word.n) enter(at + 1, speed);
                    else
                    {
                        at = -1;
                        gateOut(0, f, note.midi, 0.8, 0.02); // END
                    }
                }
            }
            aim();
            if (fresh) now.f1 = to.f1, now.f2 = to.f2, now.f3 = to.f3, nose = at >= 0 && word.s[at]->kind == 'n', fresh = false;
            now.buzz += (to.buzz - now.buzz) * (to.buzz > now.buzz ? swell : quick), now.breath += (to.breath - now.breath) * swell, now.hiss += (to.hiss - now.hiss) * quick;
            if (f % 16 == 0)
            {
                const bool nasal = at >= 0 && word.s[at]->kind == 'n';
                nose += ((nasal ? 1.0 : 0.0) - nose) * snap;
                const double glide = nasal || nose > 0.2 ? snap : slide;
                now.f1 += (to.f1 - now.f1) * glide, now.f2 += (to.f2 - now.f2) * glide, now.f3 += (to.f3 - now.f3) * glide;
                now.hissHz = to.hissHz;
                const double size = std::exp2(-(v[6] - 0.5) * 1.2 - cvAt(io, 1, i));  // a bigger head sounds lower
                res[0].set(now.f1 * size, 65 + 0.06 * now.f1 + 40 * nose, sr), res[1].set(now.f2 * size, 80 + 0.03 * now.f2 + 350 * nose, sr), res[2].set(now.f3 * size, 150 + 250 * nose, sr); // (the nose swallows what is above)
                res[3].set(3400 * size, 250, sr), res[4].set(4400 * size, 350, sr);
                fric.set(now.hissHz * std::sqrt(size), to.hissQ, sr);
            }
            phrase *= 1 - 0.8 / sr;
            const double bend = v[7] * (5 * (phrase - 0.6) + 0.35 * std::sin(kTau * 5.3 * t)); // LILT: falls over the word, and shakes a little
            const double inc = std::min(0.2, hz(note.midi + v[10] + bend) / sr);
            ph = wrap(ph + inc);
            const double saw = 2 * ph - 1 - blep(ph, inc);
            soft += (saw - soft) * (0.08 + 0.92 * (1 - v[9]) * (1 - v[9]));
            const double noise = bi(), pulse = soft * (1 - 0.7 * v[8]) + 0.5 * v[8] * noise;
            double x = 0.5 * pulse * now.buzz + 0.35 * noise * now.breath;
            for (Resonance& r : res) x = r.run(x);
            const double out = x - 0.55 * lip; // the lips lift the highs
            lip = x;
            fric.low(noise);
            io.l[i] = (float) (std::tanh(1.1 * out + 0.55 * now.hiss * fric.band) * v[12]);
        }
    }
};
} // namespace

SpokenText readSpeech(std::string_view text) noexcept
{
    SpokenText t;
    int n = 0;
    while (! text.empty() && t.words < SpokenText::kWords)
    {
        const size_t end = std::min(text.find('/'), text.size());
        std::string_view word = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        const int from = n;
        while (! word.empty() && n - from < kMostSounds)
        {
            const size_t stop = std::min(word.find(' '), word.size());
            std::string_view id = word.substr(0, stop);
            word.remove_prefix(std::min(stop + 1, word.size()));
            const bool held = ! id.empty() && id.front() == '\'';
            if (held) id.remove_prefix(1);
            for (size_t k = 0; k < std::size(kSounds); ++k)
                if (id == kSounds[k].id) { t.bytes[(size_t) n++] = (uint8_t) ((k + 1) | (held ? 128 : 0)); break; }
        }
        if (n == from) continue; // (nothing in it that can be said)
        t.start[(size_t) t.words++] = (uint16_t) from;
        t.bytes[(size_t) n++] = 0;
    }
    return t;
}

std::shared_ptr<PlugState> makeRobotTalk(uint32_t h) { return std::make_shared<RobotTalk>(h); }
int robotTalkWords() noexcept { return kWordCount; }
const char* robotTalkWord(int k) noexcept { return kWords[std::clamp(k, 0, kWordCount - 1)].text; }
} // namespace phase
