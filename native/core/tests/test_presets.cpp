// Render sweep over the factory preset of every genre (gen_presets.h, from tools/gen_presets.ts) with the full
// native chain including the master bus: every module of every preset is ported, output is finite, audible,
// within the limiter ceiling and renders faster than real time. (Cross-engine parity vs Web Audio is statistical
// and is checked by the TS side: see TODO.md.)
#include "TestUtil.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <variant>

using namespace phase;
using namespace phase::test;

namespace gen
{
using P = std::vector<std::pair<std::string, phase::ParamValue>>;
inline phase::ModuleSnapshot mod(const char* id, const char* type, P params, std::variant<std::monostate, phase::NotePattern, phase::DrumPattern> pat)
{
    phase::ModuleSnapshot m;
    m.id = id;
    m.type = phase::moduleTypeFromName(type);
    m.params = std::move(params);
    m.pattern = std::move(pat);
    return m;
}
inline phase::DrumLanePattern lane(std::initializer_list<float> w, std::initializer_list<float> v)
{
    phase::DrumLanePattern l;
    std::copy(w.begin(), w.end(), l.w.begin());
    std::copy(v.begin(), v.end(), l.v.begin());
    return l;
}
inline phase::DrumPattern drums(int length, std::initializer_list<phase::DrumLanePattern> lanes)
{
    phase::DrumPattern d;
    d.length = length;
    std::copy(lanes.begin(), lanes.end(), d.lanes.begin());
    return d;
}
} // namespace gen
#include "gen_presets.h"

TEST_CASE("Presets: every genre's factory preset renders finite, audible, limited audio faster than real time")
{
    Engine::setMasterBypassForTests(false);
    constexpr int kBars = 8;
    for (size_t i = 0; i < std::size(gen::kPresets); ++i)
    {
        const PatchSnapshot s = gen::kPresets[i]();
        for (const auto& m : s.modules) CHECK_MESSAGE(m.type != ModuleType::unknown, gen::kPresetNames[i], " module ", m.id);
        const auto t0 = std::chrono::steady_clock::now();
        const auto r = OfflineRenderer::render(s, kBars, 48000, 7);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const double audio = (double) r.left.size() / r.sampleRate;
        bool finite = true;
        double sumSq = 0;
        float peak = 0;
        for (float v : r.left)
        {
            finite &= std::isfinite(v);
            sumSq += (double) v * v;
            peak = std::max(peak, std::fabs(v));
        }
        const double rms = std::sqrt(sumSq / std::max<size_t>(1, r.left.size()));
        MESSAGE(std::string(gen::kPresetNames[i]) << ": rms " << rms << " peak " << peak << " render x" << audio / secs);
        CHECK_MESSAGE(finite, gen::kPresetNames[i]);
        CHECK_MESSAGE(rms > 0.01, gen::kPresetNames[i], " is silent");
        CHECK_MESSAGE(rms < 0.6, gen::kPresetNames[i], " is too loud");
        CHECK_MESSAGE(peak <= 1.0f, gen::kPresetNames[i]);
#ifdef NDEBUG // speed is only meaningful when optimized
        CHECK_MESSAGE(audio / secs > 2.0, gen::kPresetNames[i], " renders slower than 2x real time");
#endif
    }
    Engine::setMasterBypassForTests(true);
}

// ---- cross-engine parity (opt-in) ----
// PHASE_PARITY_DIR=<dir with parity-<genre>.wav> (npx electron . --selftest --parity=minimal,detroit --bars=4, in
// selftest-output/). Statistical, whole-file: Web Audio uses Math.random noise + band-limited wavetables, native a
// seeded Rng, so only level and coarse band energy are compared.
#include "phase/dsp/Convolver.h"

#include <cstdlib>
#include <fstream>
#include <iterator>

namespace
{
struct Wav
{
    double sr = 0;
    std::vector<float> mono;
};

bool readWav16(const std::string& path, Wav& w)
{
    std::ifstream f(path, std::ios::binary);
    std::vector<char> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (b.size() < 44) return false;
    auto u32 = [&](size_t o) { uint32_t v; std::memcpy(&v, &b[o], 4); return v; };
    auto u16 = [&](size_t o) { uint16_t v; std::memcpy(&v, &b[o], 2); return v; };
    const int ch = u16(22), bits = u16(34);
    w.sr = u32(24);
    if (bits != 16 && bits != 32) return false;
    size_t o = 12;
    while (o + 8 <= b.size() && std::string(&b[o], 4) != "data") o += 8 + u32(o + 4);
    if (o + 8 > b.size()) return false;
    const size_t n = u32(o + 4) / (size_t) (ch * bits / 8);
    o += 8;
    for (size_t i = 0; i < n && o + (size_t) ((i + 1) * ch * bits / 8) <= b.size(); ++i)
    {
        double acc = 0;
        for (int c = 0; c < ch; ++c)
        {
            if (bits == 16) { int16_t v; std::memcpy(&v, &b[o + (i * ch + c) * 2], 2); acc += v / 32768.0; }
            else { float v; std::memcpy(&v, &b[o + (i * ch + c) * 4], 4); acc += v; }
        }
        w.mono.push_back((float) (acc / ch));
    }
    return true;
}

/** Mean power (dB) in [lo, hi) Hz and overall rms, via 4096-point FFT frames (hop 4096) over the whole signal. */
struct Bands { double rmsDb = -200, low = -200, mid = -200, high = -200; };
Bands analyse(const std::vector<float>& x, double sr)
{
    constexpr int N = 4096;
    dsp::FFT fft(N);
    double sum[3] = {}, total = 0;
    int frames = 0;
    for (size_t s = 0; s + N <= x.size(); s += N, ++frames)
    {
        std::vector<std::complex<float>> buf(N);
        for (int i = 0; i < N; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / N);
            buf[(size_t) i] = (float) (x[s + (size_t) i] * w);
            total += (double) x[s + (size_t) i] * x[s + (size_t) i];
        }
        fft.transform(buf.data(), false);
        for (int k = 1; k < N / 2; ++k)
        {
            const double hz = k * sr / N, p = std::norm(buf[(size_t) k]);
            sum[hz < 200 ? 0 : hz < 2000 ? 1 : 2] += p;
        }
    }
    auto db = [&](double v) { return 10 * std::log10(std::max(v / std::max(frames, 1), 1e-20)); };
    return { 10 * std::log10(std::max(total / std::max<size_t>(1, (size_t) frames * N), 1e-20)), db(sum[0]), db(sum[1]), db(sum[2]) };
}
} // namespace

TEST_CASE("Presets: native render vs Web Audio export (PHASE_PARITY_DIR)" * doctest::skip(!std::getenv("PHASE_PARITY_DIR")))
{
    const std::string dir = std::getenv("PHASE_PARITY_DIR") ? std::getenv("PHASE_PARITY_DIR") : "";
    Engine::setMasterBypassForTests(std::getenv("PHASE_PARITY_BYPASS") != nullptr); // bypass: raw module mix, no master chain
    // PHASE_PARITY_ONLY=drums+bass: compare the files parity-<genre>_drums-bass.wav (exported with --parity=<genre>/drums+bass)
    const std::string only = std::getenv("PHASE_PARITY_ONLY") ? std::getenv("PHASE_PARITY_ONLY") : "";
    std::string suffix = only;
    std::replace(suffix.begin(), suffix.end(), '+', '-');
    for (size_t i = 0; i < std::size(gen::kPresets); ++i)
    {
        Wav web;
        if (!readWav16(dir + "/parity-" + gen::kPresetNames[i] + (only.empty() ? "" : "_" + suffix) + ".wav", web)) continue;
        const int bars = (int) std::lround((double) web.mono.size() / web.sr / (16 * 60.0 / gen::kPresets[i]().bpm / 4) );
        PatchSnapshot snap = gen::kPresets[i]();
        if (!only.empty())
        {
            std::vector<std::string> drop;
            for (const auto& m : snap.modules)
            {
                const bool source = m.type == ModuleType::drums || m.type == ModuleType::bass || m.type == ModuleType::lead || m.type == ModuleType::pad;
                const char* name[] = { "output", "clock", "drums", "bass", "lead", "pad" };
                if (source && ("+" + only + "+").find(std::string("+") + name[(int) m.type] + "+") == std::string::npos) drop.push_back(m.id);
            }
            auto dropped = [&](const std::string& id) { return std::find(drop.begin(), drop.end(), id) != drop.end(); };
            std::erase_if(snap.modules, [&](const ModuleSnapshot& m) { return dropped(m.id); });
            std::erase_if(snap.cables, [&](const CableSnapshot& c) { return dropped(c.from.module) || dropped(c.to.module); });
        }
        if (const char* ov = std::getenv("PHASE_PARITY_SET")) // "k=v;k=v" on the kept sources, as the export's "!k=v;k=v"
        {
            std::string rest = ov;
            while (!rest.empty())
            {
                const auto semi = rest.find(';');
                const std::string kv = rest.substr(0, semi);
                rest = semi == std::string::npos ? "" : rest.substr(semi + 1);
                const auto eq = kv.find('=');
                if (eq == std::string::npos) continue;
                std::string key = kv.substr(0, eq), type;
                if (const auto dot = key.find('.'); dot != std::string::npos) { type = key.substr(0, dot); key = key.substr(dot + 1); }
                for (auto& m : snap.modules)
                {
                    const bool source = m.type == ModuleType::drums || m.type == ModuleType::bass || m.type == ModuleType::lead || m.type == ModuleType::pad;
                    if (type.empty() ? !source : type != moduleTypeName(m.type)) continue;
                    bool found = false;
                    for (auto& [k, v] : m.params)
                        if (k == key) { v = std::stod(kv.substr(eq + 1)); found = true; }
                    if (!found) m.params.emplace_back(key, std::stod(kv.substr(eq + 1)));
                }
            }
        }
        const auto nat = OfflineRenderer::render(snap, bars, web.sr, 7);
        if (std::getenv("PHASE_PARITY_WRITE")) writeWav16(dir + "/native-" + gen::kPresetNames[i] + (only.empty() ? "" : "_" + suffix) + ".wav", nat.left, nat.right, (int) web.sr);
        std::vector<float> nm(nat.left.size());
        for (size_t k = 0; k < nm.size(); ++k) nm[k] = 0.5f * (nat.left[k] + nat.right[k]);
        const Bands a = analyse(web.mono, web.sr), b = analyse(nm, web.sr);
        MESSAGE(std::string(gen::kPresetNames[i]) << " (" << bars << " bars)  web/native dB: rms " << a.rmsDb << "/" << b.rmsDb << "  low "
                << a.low << "/" << b.low << "  mid " << a.mid << "/" << b.mid << "  high " << a.high << "/" << b.high);
        if (std::getenv("PHASE_PARITY_BARS")) // per-bar rms (dB), web vs native: where do the engines diverge?
        {
            const size_t bar = (size_t) (web.sr * 16 * 60.0 / gen::kPresets[i]().bpm / 4);
            std::string line;
            for (size_t k = 0; (k + 1) * bar <= std::min(web.mono.size(), nm.size()); ++k)
            {
                auto r = [&](const std::vector<float>& x) { double q = 0; for (size_t j = k * bar; j < (k + 1) * bar; ++j) q += (double) x[j] * x[j]; return 10 * std::log10(q / bar + 1e-20); };
                line += " [" + std::to_string(k) + "] " + std::to_string(r(web.mono)).substr(0, 6) + "/" + std::to_string(r(nm)).substr(0, 6);
            }
            MESSAGE(std::string(gen::kPresetNames[i]) << " per-bar:" << line);
        }
        CHECK_MESSAGE(std::fabs(a.rmsDb - b.rmsDb) < 1.5, gen::kPresetNames[i], " overall level");
        CHECK_MESSAGE(std::fabs(a.low - b.low) < 2.0, gen::kPresetNames[i], " low band");
        CHECK_MESSAGE(std::fabs(a.mid - b.mid) < 2.5, gen::kPresetNames[i], " mid band");
        CHECK_MESSAGE(std::fabs(a.high - b.high) < 3.0, gen::kPresetNames[i], " high band");
    }
    Engine::setMasterBypassForTests(true);
}

TEST_CASE("Presets: knob automation compile time (every numeric knob of four modules automated over a 32-bar song)")
{
    double worstPlain = 0, worstAuto = 0, sumPlain = 0, sumAuto = 0;
    size_t worstFrames = 0;
    for (size_t i = 0; i < std::size(gen::kPresets); ++i)
    {
        PatchSnapshot s = gen::kPresets[i]();
        s.song.enabled = true;
        s.song.parts.clear();
        s.scenes.clear();
        for (int k = 0; k < 4; ++k) s.song.parts.push_back({ "p" + std::to_string(k), "P", 8, {}, 0, {} });
        Engine e;
        e.prepare(48000, 512);
        auto timeIt = [&]() {
            double best = 1e9;
            for (int r = 0; r < 3; ++r)
            {
                const auto t0 = std::chrono::steady_clock::now();
                e.setSnapshot(s);
                best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
                e.collectGarbage();
            }
            return best;
        };
        const double plain = timeIt();
        // ramps on every numeric param of the first four non-output modules (a heavy, but plausible, arrangement)
        const double total = 32 * 16;
        int automated = 0;
        for (const ModuleSnapshot& m : s.modules)
        {
            if (automated == 4 || m.type == ModuleType::output || m.type == ModuleType::clock) continue;
            bool any = false;
            for (const auto& [k, v] : m.params)
                if (const double* d = std::get_if<double>(&v); d && automatable(m.type, k))
                {
                    s.song.automation.push_back({ m.id, k, { { 0, *d * 0.5 }, { total / 2, *d }, { total, *d * 0.75 } } });
                    any = true;
                }
            automated += any;
        }
        const double withAuto = timeIt();
        const auto st = e.automationStats();
        worstPlain = std::max(worstPlain, plain);
        worstAuto = std::max(worstAuto, withAuto);
        sumPlain += plain;
        sumAuto += withAuto;
        worstFrames = std::max(worstFrames, st.frames);
        CHECK_MESSAGE(st.frames > 0, gen::kPresetNames[i]);
    }
    const double n = (double) std::size(gen::kPresets);
    MESSAGE("setSnapshot over " << n << " presets: mean " << sumPlain / n << " ms plain, " << sumAuto / n
                                << " ms with 4 automated modules (worst " << worstPlain << " / " << worstAuto << " ms, up to "
                                << worstFrames << " frames)");
    CHECK(worstAuto < 1000); // generous: debug / sanitizer builds
}
