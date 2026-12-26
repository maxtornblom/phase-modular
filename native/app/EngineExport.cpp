// Export: the mix or each part as a 16-bit WAV (offline render on a thread), or the patterns as a MIDI file.
#include "EngineController.h"

#include "PatchLoader.h"

#include <QDir>
#include <QFile>
#include <QMetaObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
QByteArray wavPcm(const std::vector<float>& left, const std::vector<float>& right, double sampleRate, int bits)
{
    const quint32 bytes = bits == 24 ? 3 : 2;
    const quint32 frames = (quint32) std::min(left.size(), right.size());
    const quint32 dataSize = frames * 2 * bytes;
    const quint32 sr = (quint32) std::lround(sampleRate);
    QByteArray out;
    out.reserve((int) dataSize + 44);
    auto u32 = [&](quint32 v) { for (int i = 0; i < 4; ++i) out.append((char) ((v >> (8 * i)) & 255)); };
    auto u16 = [&](quint16 v) { out.append((char) (v & 255)); out.append((char) (v >> 8)); };
    out.append("RIFF", 4); u32(36 + dataSize); out.append("WAVE", 4); out.append("fmt ", 4);
    u32(16); u16(1); u16(2); u32(sr); u32(sr * 2 * bytes); u16((quint16) (2 * bytes)); u16((quint16) bits);
    out.append("data", 4); u32(dataSize);
    auto toI16 = [](float x) -> qint16 {
        const float s = std::isfinite(x) ? std::clamp(x, -1.0f, 1.0f) : 0.0f;
        return (qint16) (s < 0 ? (int) (s * 32768.0f) : (int) (s * 32767.0f));
    };
    auto toI24 = [](float x) -> qint32 {
        const float s = std::isfinite(x) ? std::clamp(x, -1.0f, 1.0f) : 0.0f;
        return (qint32) std::lround(s * 8388607.0f);
    };
    auto put24 = [&](float x) { const qint32 v = toI24(x); out.append((char) (v & 255)); out.append((char) ((v >> 8) & 255)); out.append((char) ((v >> 16) & 255)); };
    for (quint32 i = 0; i < frames; ++i)
    {
        if (bits == 24) { put24(left[i]); put24(right[i]); }
        else { u16((quint16) toI16(left[i])); u16((quint16) toI16(right[i])); }
    }
    return out;
}

QString fileName(const QString& s) { return s.toLower().replace(QRegularExpression("[^a-z0-9]+"), "-"); }
} // namespace

void EngineController::runExport(std::vector<std::pair<QString, phase::PatchSnapshot>> jobs, int bars, int bits)
{
    if (exportBusy_) return;
    if (exportThread_.joinable()) exportThread_.join();
    exportBusy_ = true;
    exportCancel_ = false;
    exportStatus_ = "Rendering…";
    emit exportChanged();
    const uint64_t seed = exportSeed_ ? exportSeed_ : QRandomGenerator::global()->generate64();
    const double sr = 48000;
    QPointer<EngineController> self(this);
    exportThread_ = std::thread([self, jobs = std::move(jobs), bars, bits, seed, sr]() {
        auto post = [self](std::function<void(EngineController&)> fn) {
            QMetaObject::invokeMethod(self.data(), [self, fn] { if (self) fn(*self); }, Qt::QueuedConnection);
        };
        QString result;
        int saved = 0;
        for (size_t i = 0; i < jobs.size() && result.isEmpty(); ++i)
        {
            const QString label = jobs.size() > 1 ? QString("Part %1/%2…").arg(i + 1).arg(jobs.size()) : QString("Rendering the mix…");
            auto r = phase::OfflineRenderer::render(jobs[i].second, bars, sr, seed, [&](double f) {
                post([label, f](EngineController& c) { c.exportStatus_ = label + QString(" %1%").arg((int) std::lround(f * 100)); emit c.exportChanged(); });
                return !self || !self->exportCancel_.load();
            });
            if (!self || self->exportCancel_) { result = "Cancelled"; break; }
            QFile f(jobs[i].first);
            if (!f.open(QIODevice::WriteOnly)) { result = "Could not write " + jobs[i].first; break; }
            f.write(wavPcm(r.left, r.right, r.sampleRate, bits));
            ++saved;
        }
        if (result.isEmpty()) result = saved == 1 ? "Saved" : QString("%1 files saved").arg(saved);
        post([result](EngineController& c) { c.exportBusy_ = false; c.exportStatus_ = result; emit c.exportChanged(); });
    });
}

void EngineController::exportMix(const QUrl& file, int bars, int bits)
{
    const auto p = loadPatchJson(js_.evaluate("phase.snapshotJson(undefined, true)").toString().toUtf8());
    if (!p.ok) { exportStatus_ = p.error; emit exportChanged(); return; }
    std::vector<std::pair<QString, phase::PatchSnapshot>> jobs;
    jobs.emplace_back(file.toLocalFile(), p.snapshot);
    runExport(std::move(jobs), bars, bits);
}

void EngineController::exportStems(const QUrl& dir, int bars, int bits, bool racks)
{
    const QVariantMap info = js_.evaluate("phase.exportInfo()").toVariant().toMap();
    const QString base = QString("phase-%1-%2bpm").arg(info["genre"].toString()).arg(info["bpm"].toInt());
    std::vector<std::pair<QString, phase::PatchSnapshot>> jobs;
    int n = 0;
    for (const auto& t : info[racks ? "racks" : "tracks"].toList())
    {
        const auto m = t.toMap();
        const auto p = loadPatchJson(js_.evaluate(QString("phase.snapshotJson('%1')").arg(m["id"].toString())).toString().toUtf8());
        if (!p.ok) continue;
        jobs.emplace_back(QDir(dir.toLocalFile()).filePath(QString("%1-%2-%3.wav").arg(base).arg(++n).arg(fileName(m["label"].toString()))), p.snapshot);
    }
    if (jobs.empty()) { exportStatus_ = "Nothing to export"; emit exportChanged(); return; }
    runExport(std::move(jobs), bars, bits);
}

QString EngineController::exportMidi(const QUrl& file, int bars)
{
    const QVariantList bytes = js_.evaluate(QString("phase.midiBytes(%1)").arg(std::max(1, bars < 0 ? (int) js_.evaluate("phase.exportInfo().songBars").toInt() : bars))).toVariant().toList();
    QByteArray out;
    for (const auto& b : bytes) out.append((char) b.toInt());
    QFile f(file.toLocalFile());
    if (!f.open(QIODevice::WriteOnly)) return "Could not write " + f.fileName();
    f.write(out);
    exportStatus_ = "MIDI saved";
    emit exportChanged();
    return {};
}

EngineController::~EngineController()
{
    setAuditions(false);
    exportCancel_ = true;
    if (exportThread_.joinable()) exportThread_.join();
}
