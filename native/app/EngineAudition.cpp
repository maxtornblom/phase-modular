// Auditions for Random: a few seeds for the next press are rendered offline (8 bars, every part playing), measured
// (phase/RackScore.h) and the best one handed to the logic (actions.setNextRoll). The style under the mouse goes first,
// then the current one; the other styles follow one by one on a single thread, and what they give is kept until it is
// used. A press before a style is done takes the best so far.
#include "EngineController.h"

#include "PatchLoader.h"
#include "phase/RackScore.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QRandomGenerator>

#include <functional>
#include <mutex>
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

/** Renders and measures a candidate; negative when cancelled or silent. */
double audition(const phase::PatchSnapshot& s, uint32_t seed, const std::atomic<bool>& cancel)
{
    const auto r = phase::OfflineRenderer::render(s, kBars, 44100, seed, [&](double) { return !cancel.load(); });
    if (cancel) return -1;
    const phase::RackFeatures f = phase::rackFeatures(r.left.data(), r.right.data(), (int) std::min(r.left.size(), r.right.size()), 44100);
    return f.level < -60 ? -1 : phase::rackPenalty(f);
}
} // namespace

struct EngineController::Audition
{
    QString key, genre;
    int turn = 0;                                                   // how often the style was pressed when this began
    bool urgent = false;
    std::atomic<bool> cancel { false };
    std::mutex lock;                                                // guards `todo` and `working`
    std::vector<std::pair<uint32_t, phase::PatchSnapshot>> todo;
    int working = 0;                                                // threads still taking work
    std::vector<std::thread> threads;
    int toMake = 0, toHear = 0;                                     // (message thread)
    double best = -1;                                               // (message thread)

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
    if (p.ok)
    {
        bool hire = false;
        {
            const std::lock_guard<std::mutex> g(job->lock);
            job->todo.emplace_back(seed, std::move(p.snapshot));
            if (job->working < (job->urgent ? kThreads : 1)) ++job->working, hire = true;
        }
        if (hire) job->threads.emplace_back(auditionWorker(job));
    }
    else heard(job, seed, -1);
    if (audition_.get() == job && job->toMake > 0)
        QTimer::singleShot(job->urgent ? 5 : 250, this, [this, job, key = job->key] { if (audition_.get() == job && job->key == key) makeCandidate(); });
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
            std::pair<uint32_t, phase::PatchSnapshot> next;
            {
                const std::lock_guard<std::mutex> g(job->lock);
                if (job->cancel || job->todo.empty()) { --job->working; return; }
                next = std::move(job->todo.back());
                job->todo.pop_back();
            }
            const double penalty = audition(next.second, next.first, job->cancel);
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, job, key, seed = next.first, penalty] {
                if (self && self->audition_.get() == job && job->key == key) self->heard(job, seed, penalty);
            }, Qt::QueuedConnection);
        }
    };
}

void EngineController::heard(Audition* job, uint32_t seed, double penalty)
{
    if (penalty >= 0 && (job->best < 0 || penalty < job->best))
    {
        job->best = penalty;
        js_.evaluate("phase.actions.setNextRoll").call({ job->key, (double) seed });
    }
    if (--job->toHear > 0) return;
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
    std::vector<double> penalty(racks.size(), -1);
    std::vector<std::thread> threads;
    for (size_t i = 0; i < racks.size(); ++i) threads.emplace_back([&, i] { penalty[i] = audition(racks[i].second, racks[i].first, cancel); });
    for (std::thread& t : threads) t.join();
    int best = -1;
    for (int i = 0; i < (int) penalty.size(); ++i)
        if (penalty[(size_t) i] >= 0 && (best < 0 || penalty[(size_t) i] < penalty[(size_t) best])) best = i;
    if (best < 0) return -1;
    js_.evaluate("phase.actions.setNextRoll").call({ key, (double) racks[(size_t) best].first });
    return penalty[(size_t) best];
}
