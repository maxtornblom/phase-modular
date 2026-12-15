#include "EngineController.h"

#include "PatchLoader.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

EngineController::EngineController(QObject* parent) : QObject(parent)
{
    left_.assign((size_t) block_, 0.0f);
    right_.assign((size_t) block_, 0.0f);
    notes_.resize(256);
    engine_.prepare(sampleRate_, block_);
    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(16);
    connect(&timer_, &QTimer::timeout, this, &EngineController::pump);
    clock_.start();
}

bool EngineController::load(const QString& path) { return show(loadPatchFile(path)); }

bool EngineController::loadLogic(const QString& bundlePath)
{
    QFile f(bundlePath);
    if (!f.open(QIODevice::ReadOnly))
    {
        status_ = "cannot open " + bundlePath;
        emit changed();
        return false;
    }
    js_.installExtensions(QJSEngine::ConsoleExtension);              // console.log
    js_.globalObject().setProperty("globalThis", js_.globalObject()); // not defined by Qt's engine
    const QJSValue r = js_.evaluate(QString::fromUtf8(f.readAll()), bundlePath);
    if (r.isError())
    {
        status_ = "logic bundle: " + r.toString();
        emit changed();
        return false;
    }
    logic_ = true;
    return refreshFromLogic();
}

void EngineController::act(const QString& fn, const QVariantList& args)
{
    if (!logic_) return;
    QJSValue f = js_.evaluate("phase.actions." + fn);
    QJSValueList list;
    for (const QVariant& a : args) list.append(js_.toScriptValue(a));
    const QJSValue r = f.call(list);
    if (r.isError()) status_ = fn + ": " + r.toString();
    refreshFromLogic();
}

void EngineController::setParam(const QString& id, const QString& key, const QVariant& value)
{
    if (!logic_) return;
    QJSValue setParam = js_.evaluate("phase.actions.setParam");
    const QJSValue r = setParam.call({ id, key, js_.toScriptValue(value) });
    if (r.isError()) status_ = "setParam: " + r.toString();
    refreshFromLogic();
}

QString EngineController::run(const QString& js)
{
    if (!logic_) return "logic not loaded";
    QElapsedTimer t;
    t.start();
    const QJSValue r = js_.evaluate(js);
    if (r.isError()) return r.toString();
    const qint64 logicMs = t.elapsed();
    const bool ok = refreshFromLogic();
    lastRun_ = QString("%1: logic %2 ms, whole update %3 ms").arg(js.left(48)).arg(logicMs).arg(t.elapsed());
    return ok ? QString() : status_;
}

bool EngineController::refreshFromLogic()
{
    const QJSValue json = js_.evaluate("phase.snapshotJson()");
    if (json.isError())
    {
        status_ = "logic: " + json.toString();
        emit changed();
        return false;
    }
    return show(loadPatchJson(json.toString().toUtf8()));
}

bool EngineController::show(const LoadedPatch& p)
{
    if (!p.ok)
    {
        status_ = p.error;
        emit changed();
        return false;
    }
    engine_.setSnapshot(p.snapshot);
    // Rebuild the QML models only when the modules or cables changed; a knob turn only fires paramChanged.
    // (module positions are not part of the structure: a move updates the QML items in place through positionChanged)
    QVariantMap positions;
    QVariantList layoutNoPos;
    for (const QVariant& lv : p.layout)
    {
        QVariantMap m = lv.toMap();
        positions[m["id"].toString()] = QVariantMap { { "x", m["x"] }, { "y", m["y"] } };
        m.remove("x");
        m.remove("y");
        layoutNoPos.append(m);
    }
    const QByteArray structure = QJsonDocument(QJsonObject { { "l", QJsonArray::fromVariantList(layoutNoPos) }, { "c", QJsonArray::fromVariantList(p.cables) } }).toJson(QJsonDocument::Compact);
    const bool rebuilt = structure != structure_;
    const QVariantMap before = values_, beforePatterns = patterns_, beforePositions = positions_;
    positions_ = positions;
    values_ = p.values;
    patterns_ = p.patterns;
    if (rebuilt)
    {
        structure_ = structure;
        layout_ = p.layout;
        cables_ = p.cables;
        emit structureChanged();
    }
    else
        for (auto m = values_.cbegin(); m != values_.cend(); ++m)
        {
            const QVariantMap now = m.value().toMap(), old = before.value(m.key()).toMap();
            for (auto k = now.cbegin(); k != now.cend(); ++k)
                if (old.value(k.key()) != k.value()) emit paramChanged(m.key(), k.key(), k.value());
        }
    if (!rebuilt)
        for (auto m = positions_.cbegin(); m != positions_.cend(); ++m)
            if (beforePositions.value(m.key()) != m.value())
                emit positionChanged(m.key(), m.value().toMap()["x"].toDouble(), m.value().toMap()["y"].toDouble());
    // patterns: tell QML about every module whose pattern differs (also after a rebuild: new delegates read patternOf)
    if (!rebuilt)
        for (auto m = patterns_.cbegin(); m != patterns_.cend(); ++m)
            if (beforePatterns.value(m.key()) != m.value()) emit patternChanged(m.key(), m.value().toMap());
    status_ = QString("%1 modules, %2 cables, %3 BPM").arg(p.snapshot.modules.size()).arg(p.snapshot.cables.size()).arg(p.snapshot.bpm);
    if (p.racks != racks_ || p.rackView != rackView_ || p.hasChain != hasChain_)
    {
        racks_ = p.racks;
        rackView_ = p.rackView;
        hasChain_ = p.hasChain;
        emit racksChanged();
    }
    emit changed();
    return true;
}

bool EngineController::openAudio()
{
    audio_ = std::make_unique<AudioOut>(engine_);
    audioError_ = QString::fromStdString(audio_->open());
    if (!audioError_.isEmpty()) audio_.reset();
    emit changed();
    return audio_ != nullptr;
}

QString EngineController::audioText() const
{
    if (!audio_) return audioError_.isEmpty() ? "no audio (silent timer)" : "audio error: " + audioError_;
    return QString("%1 @ %2 Hz, block %3, xruns %4").arg(QString::fromStdString(audio_->deviceName())).arg(audio_->sampleRate()).arg(audio_->blockSize()).arg(audio_->xruns());
}

void EngineController::play()
{
    if (playing_) return;
    engine_.play();
    playing_ = true;
    owed_ = 0;
    pending_.clear();
    last_ = clock_.nsecsElapsed();
    timer_.start();
    emit changed();
}

void EngineController::stop()
{
    if (!playing_) return;
    engine_.stop();
    if (!audio_) pump(); // let the stop reach the engine and fade the voices
    timer_.stop();
    playing_ = false;
    emit changed();
}

void EngineController::deliverActivity()
{
    engine_.drainActivity([&](const phase::ActivityOut& a) { pending_.push_back(a); });
    const double now = engine_.transport().now;
    while (!pending_.empty() && pending_.front().time <= now)
    {
        const phase::ActivityOut a = pending_.front();
        pending_.pop_front();
        std::string id;
        if (!engine_.handleToId(a.moduleHandle, id)) continue; // not a module (the song position event)
        ++events_;
        emit activity(QString::fromStdString(id), a.value);
    }
}

void EngineController::pump()
{
    if (audio_ && audio_->running())
    {
        // the audio device thread renders; this timer only reads events and meters for the UI
        deliverActivity();
        level_ = std::max((double) engine_.meters().masterPeak, level_ * 0.9);
        engine_.collectGarbage();
        emit changed();
        return;
    }
    const qint64 now = clock_.nsecsElapsed();
    owed_ += double(now - last_) * 1e-9 * sampleRate_;
    last_ = now;
    double peak = 0;
    while (owed_ >= block_)
    {
        owed_ -= block_;
        float* out[2] = { left_.data(), right_.data() };
        phase::NoteBlock nb { notes_.data(), (int) notes_.size(), 0 };
        engine_.process(out, 2, block_, nb);
        for (int i = 0; i < block_; ++i) peak = std::max(peak, (double) std::abs(left_[(size_t) i]));
    }
    deliverActivity();
    level_ = std::max(peak, level_ * 0.9);
    engine_.collectGarbage();
    emit changed();
}
