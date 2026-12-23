// Auditions for Random: a few seeds for the next press are rendered offline (8 bars, every part playing), measured
// (phase/RackScore.h) and the best one handed to the logic (actions.setNextRoll). Then the auto-mix: the roles of that take
// (kick, hats, bass, pads ...) are rendered one by one, the logic turns their loudness into gains (src/core/generate/mixdown.ts),
// the whole take is heard once more with them, and the gains go with the seed: the press sets the level knobs. The style under
// the mouse goes first, then the current one; the other styles follow one by one on a single thread, and what they give is kept
// until it is used. A press before a style is done takes the best so far, unmixed.
#include "EngineController.h"

#include "PatchLoader.h"
#include "phase/RackScore.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>
#include <functional>
#include <mutex>
#include <tuple>
#include <vector>

#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace
{
constexpr int kCandidates = 6, kThreads = 3;           // the style about to be pressed
constexpr int kOtherCandidates = 3;                    // the styles that may be pressed some time (one thread)
constexpr int kBars = 8;

constexpr int kMixPasses = 2;                          // whole renders to check the gains with, at most

/** What a render sounds like. */
struct Ear
{
    double penalty = -1; // negative when cancelled or silent
    double lufs = -120;
};

Ear listen(const phase::PatchSnapshot& s, uint32_t seed, const std::atomic<bool>& cancel)
{
    const auto r = phase::OfflineRenderer::render(s, kBars, 44100, seed, [&](double) { return !cancel.load(); });
    if (cancel) return {};
    const int n = (int) std::min(r.left.size(), r.right.size());
    const phase::RackFeatures f = phase::rackFeatures(r.left.data(), r.right.data(), n, 44100);
    if (f.level < -100) return {};
    return { f.level < -60 ? -1 : phase::rackPenalty(f), phase::loudness(r.left.data(), r.right.data(), n, 44100) };
}

/** One role of a take on its own. */
struct Stem
{
    QString role;
    bool locked = false;
    phase::PatchSnapshot snapshot;
    double lufs = -120;
};

/** The stems the logic asks for: the take without the modules a role does not need, the other roles' level knobs at zero. */
std::vector<Stem> stemsOf(const QByteArray& json)
{
    std::vector<Stem> out;
    const LoadedPatch p = loadPatchJson(json);
    if (!p.ok) return out;
    for (const QJsonValue& v : QJsonDocument::fromJson(json).object()["stems"].toArray())
    {
        const QJsonObject o = v.toObject();
        Stem s;
        s.role = o["role"].toString();
        s.locked = o["locked"].toBool();
        s.snapshot = p.snapshot;
        std::vector<std::string> keep;
        for (const QJsonValue& k : o["keep"].toArray()) keep.push_back(k.toString().toStdString());
        const auto gone = [&](const std::string& id) { return std::find(keep.begin(), keep.end(), id) == keep.end(); };
        std::erase_if(s.snapshot.modules, [&](const phase::ModuleSnapshot& m) { return gone(m.id); });
        std::erase_if(s.snapshot.cables, [&](const phase::CableSnapshot& c) { return gone(c.from.module) || gone(c.to.module); });
        for (const QJsonValue& k : o["mute"].toArray())
            for (phase::ModuleSnapshot& m : s.snapshot.modules)
                if (m.id == k.toArray().at(0).toString().toStdString())
                    for (auto& [id, value] : m.params)
                        if (id == k.toArray().at(1).toString().toStdString()) value = 0.0;
        out.push_back(std::move(s));
    }
    return out;
}
} // namespace

/** Something to render: a candidate, a stem of the best one, or that one with its gains. */
struct EngineController::AuditionWork
{
    enum Kind { take, stem, check } kind = take;
    uint32_t seed = 0;
    size_t index = 0;
    phase::PatchSnapshot snapshot;
};

struct EngineController::Audition
{
    QString key, genre;
    int turn = 0;                                                   // how often the style was pressed when this began
    bool urgent = false;
    std::atomic<bool> cancel { false };
    std::mutex lock;                                                // guards `todo` and `working`
    std::vector<AuditionWork> todo;
    int working = 0;                                                // threads still taking work
    std::vector<std::thread> threads;
    int toMake = 0, toHear = 0;                                     // (message thread)
    double best = -1;                                               // (message thread, as all below)
    uint32_t bestSeed = 0;
    std::vector<Stem> stems;                                        // the auto-mix of the best take
    QJSValue levels, gains;
    int pass = 0;
    QElapsedTimer clock;

    ~Audition()
    {
        cancel = true;
        for (std::thread& t : threads) t.join();
    }
};

void EngineController::setAuditions(bool on)
{
    auditions_ = on;
    auditionTimer_.stop();
    audition_.reset();
    if (on) scheduleAudition();
}

void EngineController::scheduleAudition()
{
    if (auditions_ && logic_) auditionTimer_.start(700); // (restarted on each change: not while a knob is being turned)
}

void EngineController::expectStyle(const QString& genre)
{
    expected_ = genre;
    if (auditions_ && logic_ && !genre.isEmpty()) auditionTimer_.start(60);
}

void EngineController::startAudition()
{
    if (!auditions_) return;
    if (exportBusy_) { auditionTimer_.start(2000); return; }
    const QJSValue next = js_.evaluate("phase.actions.nextAudition").call({ expected_ });
    if (!next.isObject()) { audition_.reset(); return; } // every style is ready
    const QString key = next.property("key").toString();
    const int turn = next.property("turn").toInt();
    if (audition_ && audition_->key == key && audition_->turn == turn) return; // at work on it
    audition_.reset();
    audition_ = std::make_shared<Audition>();
    audition_->key = key;
    audition_->turn = turn;
    audition_->genre = next.property("genre").toString();
    audition_->urgent = next.property("urgent").toBool();
    audition_->toMake = audition_->toHear = audition_->urgent ? kCandidates : kOtherCandidates;
    makeCandidate();
}

/** Builds one candidate (on the message thread: the generators live in the logic) and gives it to a render thread. One per
 *  turn of the event loop, so the window stays smooth. */
void EngineController::makeCandidate()
{
    Audition* job = audition_.get();
    if (!job || job->toMake <= 0) return;
    --job->toMake;
    static const bool log = qEnvironmentVariableIsSet("PHASE_AUDITION_LOG");   // how long each take keeps the window busy, and which styles are ready
    QElapsedTimer busy;
    busy.start();
    const uint32_t seed = QRandomGenerator::global()->generate();
    LoadedPatch p = loadPatchJson(js_.evaluate("phase.auditionJson").call({ (double) seed, job->genre }).toString().toUtf8());
    if (log) qInfo("audition %s: built in %lld ms", qPrintable(job->genre), (long long) busy.elapsed());
    if (p.ok) give(job, { AuditionWork::take, seed, 0, std::move(p.snapshot) });
    else heard(job, seed, -1);
    if (audition_.get() == job && job->toMake > 0)
        QTimer::singleShot(job->urgent ? 5 : 250, this, [this, job, key = job->key] { if (audition_.get() == job && job->key == key) makeCandidate(); });
}

/** Queues something to render, on another thread as long as there may be more. */
void EngineController::give(Audition* job, AuditionWork&& work)
{
    bool hire = false;
    {
        const std::lock_guard<std::mutex> g(job->lock);
        job->todo.push_back(std::move(work));
        if (job->working < (job->urgent ? kThreads : 1)) ++job->working, hire = true;
    }
    if (hire) job->threads.emplace_back(auditionWorker(job));
}

std::function<void()> EngineController::auditionWorker(Audition* job)
{
    QPointer<EngineController> self(this); // (the job's destructor joins its threads)
    return [self, job, key = job->key] {
#ifdef __linux__
        setpriority(PRIO_PROCESS, (id_t) syscall(SYS_gettid), 15); // this thread only: never in the way of the sound
#endif
        for (;;)
        {
            AuditionWork next;
            {
                const std::lock_guard<std::mutex> g(job->lock);
                if (job->cancel || job->todo.empty()) { --job->working; return; }
                next = std::move(job->todo.back());
                job->todo.pop_back();
            }
            const Ear ear = listen(next.snapshot, next.seed, job->cancel);
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, job, key, ear, kind = next.kind, seed = next.seed, index = next.index] {
                if (!self || self->audition_.get() != job || job->key != key) return;
                if (kind == AuditionWork::take) self->heard(job, seed, ear.penalty);
                else if (kind == AuditionWork::stem) self->heardStem(job, index, ear.lufs);
                else self->heardMix(job, ear.lufs, ear.penalty);
            }, Qt::QueuedConnection);
        }
    };
}

void EngineController::heard(Audition* job, uint32_t seed, double penalty)
{
    if (penalty >= 0 && (job->best < 0 || penalty < job->best))
    {
        job->best = penalty;
        job->bestSeed = seed;
        js_.evaluate("phase.actions.setNextRoll").call({ job->key, (double) seed });
    }
    if (--job->toHear > 0) return;
    if (job->best >= 0)
    {
        job->clock.start();
        job->stems = stemsOf(js_.evaluate("phase.auditionStemsJson").call({ (double) job->bestSeed, job->genre }).toString().toUtf8());
        job->toHear = (int) job->stems.size();
        for (size_t i = 0; i < job->stems.size(); ++i) give(job, { AuditionWork::stem, job->bestSeed, i, std::move(job->stems[i].snapshot) });
        if (job->toHear > 0) return;
    }
    auditionReady(job);
}

/** The roles as the logic wants them: [{role, locked, lufs}]. */
QJSValue EngineController::stemLevels(const std::vector<std::tuple<QString, bool, double>>& stems)
{
    QJSValue list = js_.newArray((uint) stems.size());
    for (size_t i = 0; i < stems.size(); ++i)
    {
        QJSValue o = js_.newObject();
        o.setProperty("role", std::get<0>(stems[i]));
        o.setProperty("locked", std::get<1>(stems[i]));
        o.setProperty("lufs", std::get<2>(stems[i]));
        list.setProperty((quint32) i, o);
    }
    return list;
}

void EngineController::heardStem(Audition* job, size_t index, double lufs)
{
    job->stems[index].lufs = lufs;
    if (--job->toHear > 0) return;
    std::vector<std::tuple<QString, bool, double>> list;
    for (const Stem& s : job->stems) list.emplace_back(s.role, s.locked, s.lufs);
    job->levels = stemLevels(list);
    job->gains = js_.evaluate("phase.actions.mixBalance").call({ job->levels, job->genre });
    checkMix(job);
}

void EngineController::checkMix(Audition* job)
{
    LoadedPatch p = loadPatchJson(js_.evaluate("phase.auditionJson").call({ (double) job->bestSeed, job->genre, job->gains }).toString().toUtf8());
    if (p.ok) give(job, { AuditionWork::check, job->bestSeed, 0, std::move(p.snapshot) });
    else auditionReady(job);
}

void EngineController::heardMix(Audition* job, double lufs, double penalty)
{
    const double before = job->gains.property("all").toNumber();
    job->gains = js_.evaluate("phase.actions.mixTrim").call({ job->gains, lufs, job->levels });
    const double moved = std::fabs(job->gains.property("all").toNumber() - (std::isfinite(before) ? before : 0.0));
    if (++job->pass < kMixPasses && moved > 1) { checkMix(job); return; } // (a big step: the master answers differently)
    js_.evaluate("phase.actions.setNextRoll").call({ job->key, (double) job->bestSeed, job->gains });
    if (qEnvironmentVariableIsSet("PHASE_AUDITION_LOG"))
        qInfo("audition %s: mixed in %lld ms (%d roles, %d checks), %.1f LUFS, penalty %.2f -> %.2f", qPrintable(job->genre), (long long) job->clock.elapsed(), (int) job->stems.size(), job->pass, lufs, job->best, penalty);
    auditionReady(job);
}

void EngineController::auditionReady(Audition* job)
{
    if (qEnvironmentVariableIsSet("PHASE_AUDITION_LOG")) qInfo("audition %s: ready, best %.2f", qPrintable(job->genre), job->best);
    js_.evaluate("phase.actions.auditionDone").call({ job->key });
    auditionTimer_.start(job->urgent ? 50 : 400); // the next style
}

double EngineController::auditionNow(int candidates, uint32_t firstSeed)
{
    const QString key = js_.evaluate("phase.actions.auditionKey()").toString();
    if (key.isEmpty()) return -1;
    const std::atomic<bool> cancel { false };
    std::vector<std::pair<uint32_t, phase::PatchSnapshot>> racks;
    for (int i = 0; i < candidates; ++i)
    {
        const uint32_t seed = (firstSeed + (uint32_t) i) * 2654435761u;
        LoadedPatch p = loadPatchJson(js_.evaluate("phase.auditionJson").call({ (double) seed }).toString().toUtf8());
        if (p.ok) racks.emplace_back(seed, std::move(p.snapshot));
    }
    std::vector<Ear> ears(racks.size());
    std::vector<std::thread> threads;
    for (size_t i = 0; i < racks.size(); ++i) threads.emplace_back([&, i] { ears[i] = listen(racks[i].second, racks[i].first, cancel); });
    for (std::thread& t : threads) t.join();
    int best = -1;
    for (int i = 0; i < (int) ears.size(); ++i)
        if (ears[(size_t) i].penalty >= 0 && (best < 0 || ears[(size_t) i].penalty < ears[(size_t) best].penalty)) best = i;
    if (best < 0) return -1;
    // the auto-mix, as in heard() .. heardMix()
    const uint32_t seed = racks[(size_t) best].first;
    const bool log = qEnvironmentVariableIsSet("PHASE_AUDITION_LOG");
    std::vector<Stem> stems = stemsOf(js_.evaluate("phase.auditionStemsJson").call({ (double) seed }).toString().toUtf8());
    threads.clear();
    for (Stem& s : stems) threads.emplace_back([&] { s.lufs = listen(s.snapshot, seed, cancel).lufs; });
    for (std::thread& t : threads) t.join();
    std::vector<std::tuple<QString, bool, double>> list;
    QString said;
    for (const Stem& s : stems) list.emplace_back(s.role, s.locked, s.lufs), said += QString(" %1 %2").arg(s.role).arg(s.lufs, 0, 'f', 1);
    const QJSValue levels = stemLevels(list);
    QJSValue gains = js_.evaluate("phase.actions.mixBalance").call({ levels });
    for (int pass = 0; pass < kMixPasses; ++pass)
    {
        const LoadedPatch p = loadPatchJson(js_.evaluate("phase.auditionJson").call({ (double) seed, QJSValue(), gains }).toString().toUtf8());
        if (!p.ok) break;
        const Ear whole = listen(p.snapshot, seed, cancel);
        const double before = gains.property("all").toNumber();
        gains = js_.evaluate("phase.actions.mixTrim").call({ gains, whole.lufs, levels });
        if (log) qInfo("mix%s | whole %.1f all %.1f penalty %.2f -> %.2f", qPrintable(said), whole.lufs, gains.property("all").toNumber(), ears[(size_t) best].penalty, whole.penalty);
        if (std::fabs(gains.property("all").toNumber() - (std::isfinite(before) ? before : 0.0)) <= 1) break;
    }
    js_.evaluate("phase.actions.setNextRoll").call({ key, (double) seed, gains });
    return ears[(size_t) best].penalty;
}
