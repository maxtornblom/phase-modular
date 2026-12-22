// Auditions for Random: while a rack plays, a few seeds for the next press are rendered offline (8 bars, every part
// playing), measured (phase/RackScore.h) and the best one handed to the logic (actions.setNextRoll). A press before they
// are done takes the best so far; a press in another style, or with other parts locked, rolls as it comes.
#include "EngineController.h"

#include "PatchLoader.h"
#include "phase/RackScore.h"

#include <QCoreApplication>
#include <QPointer>
#include <QRandomGenerator>

#include <mutex>
#include <vector>

#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace
{
constexpr int kCandidates = 6;
constexpr int kThreads = 3;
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
    QString key;
    std::atomic<bool> cancel { false };
    std::mutex lock;                                                // guards `todo`
    std::vector<std::pair<uint32_t, phase::PatchSnapshot>> todo;
    std::vector<std::thread> threads;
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

void EngineController::startAudition()
{
    if (!auditions_) return;
    if (exportBusy_) { auditionTimer_.start(2000); return; }
    const QString key = js_.evaluate("phase.actions.auditionKey()").toString();
    if (audition_ && audition_->key == key) return; // the seeds at hand still hold
    audition_.reset();
    if (key.isEmpty()) return;
    auto a = std::make_shared<Audition>();
    a->key = key;
    const QJSValue json = js_.evaluate("phase.auditionJson");
    for (int i = 0; i < kCandidates; ++i)
    {
        const uint32_t seed = QRandomGenerator::global()->generate();
        LoadedPatch p = loadPatchJson(json.call({ (double) seed }).toString().toUtf8());
        if (p.ok) a->todo.emplace_back(seed, std::move(p.snapshot));
    }
    audition_ = a;
    QPointer<EngineController> self(this);
    Audition* job = a.get(); // its destructor joins the threads
    for (int t = 0; t < kThreads; ++t)
        a->threads.emplace_back([self, job, key] {
#ifdef __linux__
            setpriority(PRIO_PROCESS, (id_t) syscall(SYS_gettid), 15); // this thread only: never in the way of the sound
#endif
            for (;;)
            {
                std::pair<uint32_t, phase::PatchSnapshot> next;
                {
                    const std::lock_guard<std::mutex> g(job->lock);
                    if (job->cancel || job->todo.empty()) return;
                    next = std::move(job->todo.back());
                    job->todo.pop_back();
                }
                const double penalty = audition(next.second, next.first, job->cancel);
                if (penalty < 0) continue;
                QMetaObject::invokeMethod(QCoreApplication::instance(), [self, job, key, seed = next.first, penalty] {
                    if (!self || self->audition_.get() != job || job->key != key || (job->best >= 0 && penalty >= job->best)) return;
                    job->best = penalty;
                    self->js_.evaluate("phase.actions.setNextRoll").call({ key, (double) seed });
                }, Qt::QueuedConnection);
            }
        });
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
