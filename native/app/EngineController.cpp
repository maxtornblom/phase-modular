#include "EngineController.h"

#include "PatchLoader.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <phase/Semantics.h>

#include <algorithm>
#include <utility>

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
    autosaveTimer_.setSingleShot(true);
    autosaveTimer_.setInterval(1500);
    connect(&autosaveTimer_, &QTimer::timeout, this, &EngineController::autosaveNow);
    auditionTimer_.setSingleShot(true);
    connect(&auditionTimer_, &QTimer::timeout, this, &EngineController::startAudition);
}

bool EngineController::load(const QString& path) { return show(loadPatchFile(path)); }

namespace
{
/** localStorage for the logic bundle (settings, the preset library): backed by the app's QSettings. */
class StorageShim : public QObject
{
    Q_OBJECT
public:
    explicit StorageShim(QObject* parent) : QObject(parent) {}
    Q_INVOKABLE QVariant getItem(const QString& key) const { QSettings s; return s.contains("ls/" + key) ? s.value("ls/" + key) : QVariant::fromValue(nullptr); }
    Q_INVOKABLE void setItem(const QString& key, const QString& v) { QSettings s; s.setValue("ls/" + key, v); }
    Q_INVOKABLE void removeItem(const QString& key) { QSettings s; s.remove("ls/" + key); }
};
} // namespace

void EngineController::installStorage()
{
    js_.globalObject().setProperty("localStorage", js_.newQObject(new StorageShim(this)));
}

void EngineController::scheduleAutosave()
{
    if (!logic_ || !autosaveAllowed_ || settings_.value("autosave", true).toBool() == false) return;
    if (!autosaveTimer_.isActive()) autosaveTimer_.start(); // 1.5 s after the last change (restarted on each one)
    else autosaveTimer_.start();
}

void EngineController::autosaveNow()
{
    if (!autosaveAllowed_) return;
    const QJSValue r = js_.evaluate("phase.serialize()");
    if (r.isError() || !r.isString()) return;
    QSettings().setValue("autosave", r.toString());
}

bool EngineController::restoreAutosave()
{
    const QString text = QSettings().value("autosave").toString();
    if (!logic_ || text.isEmpty()) return false;
    const QJSValue r = js_.evaluate("phase.loadJson").call({ text });
    if (r.isError()) return false;
    return refreshFromLogic();
}

bool EngineController::saveForUpdate(const QString& version)
{
    if (!logic_) return false;
    const QJSValue r = js_.evaluate("phase.serialize()");
    if (r.isError() || !r.isString()) return false;
    stop();
    QSettings s;
    s.setValue("update/resume", r.toString());
    s.setValue("update/target", version);
    s.sync();
    return s.status() == QSettings::NoError;
}

bool EngineController::resumeAfterUpdate()
{
    QSettings s;
    const QString text = s.value("update/resume").toString();
    if (!logic_ || text.isEmpty()) return false;
    s.remove("update/resume");
    const QJSValue r = js_.evaluate("phase.loadJson").call({ text });
    return !r.isError() && refreshFromLogic();
}

void EngineController::dropUpdate() { QSettings s; s.remove("update/resume"); s.remove("update/target"); }

void EngineController::releaseAudio() { audio_.reset(); }

QString EngineController::saveFile(const QUrl& file)
{
    const QJSValue r = js_.evaluate("phase.serialize()");
    if (r.isError()) return r.toString();
    QFile f(file.toLocalFile());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return "cannot write " + file.toLocalFile();
    f.write(r.toString().toUtf8());
    return {};
}

QString EngineController::openFile(const QUrl& file)
{
    QFile f(file.toLocalFile());
    if (!f.open(QIODevice::ReadOnly)) return "cannot read " + file.toLocalFile();
    const QJSValue r = js_.evaluate("phase.loadJson").call({ QString::fromUtf8(f.readAll()) });
    if (r.isError()) return r.toString();
    return refreshFromLogic() ? QString() : status_;
}

bool EngineController::loadLogic(const QString& bundlePath)
{
    QFile f(bundlePath);
    if (!f.open(QIODevice::ReadOnly))
    {
        status_ = "cannot open " + bundlePath;
        emit changed();
        return false;
    }
    installStorage();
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
    refreshSettings();
    emit logicLoaded();
    return refreshFromLogic();
}

QVariant EngineController::call(const QString& path, const QVariantList& args)
{
    if (!logic_) return {};
    QJSValue f = js_.evaluate("phase." + path);
    QJSValueList list;
    for (const QVariant& a : args) list.append(js_.toScriptValue(a));
    const QJSValue r = f.call(list);
    return r.isError() ? QVariant() : r.toVariant();
}

void EngineController::act(const QString& fn, const QVariantList& args)
{
    if (!logic_) return;
    QJSValue f = js_.evaluate(fn.contains('.') ? "phase." + fn : "phase.actions." + fn); // "song.commitLanes" or a plain action name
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
    static const bool timing = qEnvironmentVariableIsSet("PHASE_TIMING"); // prints what one change costs
    QElapsedTimer clock;
    clock.start();
    const QJSValue json = js_.evaluate(QString("phase.liveJson(%1)").arg(shown_.rev));
    if (json.isError())
    {
        status_ = "logic: " + json.toString();
        emit changed();
        return false;
    }
    const double made = clock.nsecsElapsed() / 1e6;
    const QByteArray text = json.toString().toUtf8();
    LoadedPatch loaded = loadPatchJson(text);
    for (const QString& name : loaded.same)
    {
        if (name == "layout") loaded.layout = shown_.layout;
        else if (name == "rackCables") loaded.cables = shown_.cables;
        else if (name == "patterns") loaded.patterns = shown_.patterns;
        else if (name == "arrange") loaded.arrange = shown_.arrange;
        else if (name == "mixer") loaded.mixer = shown_.mixer;
        else if (name == "quiet") loaded.quiet = shown_.quiet;
        else if (name == "notes") loaded.notes = shown_.notes;
    }
    const double read = clock.nsecsElapsed() / 1e6;
    const bool ok = show(loaded);
    if (timing) qInfo("refresh: logic %.1f ms, read %.1f ms (%d kB), show %.1f ms", made, read - made, (int) text.size() / 1024, clock.nsecsElapsed() / 1e6 - read);
    if (ok) scheduleAutosave();
    if (ok) scheduleAudition();
    if (const int tick = eval("phase.store.get().fitTick").toInt(); ok && tick != fitTick_)
    {
        fitTick_ = tick;
        emit fitRequested();
    }
    return ok;
}

bool EngineController::show(const LoadedPatch& p)
{
    if (!p.ok)
    {
        status_ = p.error;
        shown_ = {}; // the next one comes whole
        emit changed();
        return false;
    }
    shown_ = p;
    engine_.setSnapshot(p.snapshot);
    const auto idSet = [](const QVariant& v) {
        const QStringList ids = v.toStringList();
        return QSet<QString>(ids.begin(), ids.end());
    };
    alwaysQuiet_ = idSet(p.quiet["always"]);
    quietParts_.clear();
    for (const QVariant& pv : p.quiet["parts"].toList()) quietParts_.emplace_back(pv.toMap()["bars"].toInt(), idSet(pv.toMap()["ids"]));
    if (quietParts_.empty()) songBar_ = -1; // the song is off
    bpm_ = p.snapshot.bpm;
    if (audio_) audio_->metronome.bpm = bpm_;
    // Rebuild the QML models only when the modules or cables changed; a knob turn only fires paramChanged.
    // (module positions are not part of the structure: a move updates the QML items in place through positionChanged)
    const bool drawnSame = p.same.contains("layout") && p.same.contains("rackCables"); // (most of the work of a knob step, and never needed for one)
    QVariantMap positions = positions_;
    bool rebuilt = false;
    QByteArray structure;
    if (!drawnSame)
    {
        positions.clear();
        QVariantList layoutNoPos;
        for (const QVariant& lv : p.layout)
        {
            QVariantMap m = lv.toMap();
            positions[m["id"].toString()] = QVariantMap { { "x", m["x"] }, { "y", m["y"] } };
            m.remove("x");
            m.remove("y");
            layoutNoPos.append(m);
        }
        structure = QJsonDocument(QJsonObject { { "l", QJsonArray::fromVariantList(layoutNoPos) }, { "c", QJsonArray::fromVariantList(p.cables) } }).toJson(QJsonDocument::Compact);
        rebuilt = structure != structure_;
    }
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
    status_ = QString("%1 modules, %2 cables, %3 BPM").arg(p.layout.size()).arg(p.cables.size()).arg(p.snapshot.bpm);
    if (p.arrange != arrange_)
    {
        arrange_ = p.arrange;
        emit arrangeChanged();
    }
    if (p.mixer != mixer_)
    {
        mixer_ = p.mixer;
        emit mixerChanged();
    }
    if (p.master != master_)
    {
        master_ = p.master;
        emit masterChanged();
    }
    if (p.notes != rackNotes_)
    {
        rackNotes_ = p.notes;
        emit notesChanged();
    }
    if (p.globals != globals_)
    {
        globals_ = p.globals;
        emit globalsChanged();
    }
    if (p.harmony != harmony_)
    {
        harmony_ = p.harmony;
        emit harmonyChanged();
    }
    if (p.racks != racks_ || p.rackView != rackView_ || p.hasChain != hasChain_)
    {
        racks_ = p.racks;
        rackView_ = p.rackView;
        hasChain_ = p.hasChain;
        emit racksChanged();
    }
    updateQuiet();
    emit changed();
    return true;
}

bool EngineController::openAudio()
{
    audio_ = std::make_unique<AudioOut>(engine_);
    audioError_ = QString::fromStdString(audio_->open());
    if (!audioError_.isEmpty()) audio_.reset();
    if (audio_) { audio_->metronome.bpm = bpm_; audio_->metronome.on = settings_.value("metronome").toBool(); }
    emit changed();
    return audio_ != nullptr;
}

QString EngineController::audioText() const
{
    if (!audio_) return audioError_.isEmpty() ? "no audio (silent timer)" : "audio error: " + audioError_;
    return QString("%1 @ %2 Hz, block %3, xruns %4").arg(QString::fromStdString(audio_->deviceName())).arg(audio_->sampleRate()).arg(audio_->blockSize()).arg(audio_->xruns());
}

void EngineController::play(bool resume)
{
    if (playing_) return;
    engine_.play(resume);
    playing_ = true;
    owed_ = 0;
    pending_.clear();
    readPeaks();
    peaks_.clear(); // (what was left from before the stop)
    songBar_ = -1;
    updateQuiet();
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
    songBar_ = -1;
    updateQuiet();
    emit changed();
}

void EngineController::updateQuiet()
{
    QSet<QString> now = alwaysQuiet_;
    int end = 0;
    for (const auto& [bars, ids] : quietParts_)
    {
        end += bars;
        if (songBar_ >= 0 && songBar_ < end)
        {
            now.unite(ids);
            break;
        }
    }
    const QSet<QString> before = std::exchange(quiet_, now);
    for (const QString& id : now)
        if (!before.contains(id)) emit quieted(id);
}

void EngineController::deliverActivity()
{
    // live meters (LFO output, compressor reduction)
    std::vector<std::pair<std::string, float>> mm;
    engine_.moduleMeters(mm);
    for (const auto& [id, v] : mm) meters_[QString::fromStdString(id)] = v;
    engine_.drainActivity([&](const phase::ActivityOut& a) { pending_.push_back(a); });
    const double now = engine_.transport().now;
    while (!pending_.empty() && pending_.front().time <= now)
    {
        const phase::ActivityOut a = pending_.front();
        pending_.pop_front();
        std::string id;
        if (!engine_.handleToId(a.moduleHandle, id)) continue; // a module that is gone
        ++events_;
        if (id == phase::kSongActivityId) // the song position: it picks the section and what rests in it
        {
            songBar_ = (int) a.value;
            updateQuiet();
        }
        const QString module = QString::fromStdString(id);
        if (!quiet_.contains(module)) emit activity(module, a.value);
    }
}

void EngineController::readPeaks()
{
    // a channel that leaves the rack in several places has a node that hears them together (`meter:`, src/core/channels.ts)
    QHash<QString, QPointF> strips, sums;
    engine_.takeStripPeaks([&](const std::string& node, float l, float r) {
        const QString id = QString::fromStdString(node);
        if (id.startsWith("strip:")) strips[id.mid(6)] = QPointF(l, r);
        else if (id.startsWith("meter:")) sums[id.mid(6)] = QPointF(l, r);
    });
    strips.insert(sums);
    for (auto i = strips.begin(); i != strips.end(); ++i)
    {
        const QPointF was = peaks_.value(i.key()) * 0.9;
        *i = QPointF(std::max(i->x(), was.x()), std::max(i->y(), was.y()));
    }
    peaks_ = std::move(strips); // (a channel that is gone goes with it)
}

void EngineController::pump()
{
    if (audio_ && audio_->running())
    {
        // the audio device thread renders; this timer only reads events and meters for the UI
        deliverActivity();
        const phase::MeterView mv = engine_.meters();
        peak_ = mv.masterPeak;
        level_ = std::max(peak_, level_ * 0.9);
        levelL_ = std::max((double) mv.peakL, levelL_ * 0.9);
        levelR_ = std::max((double) mv.peakR, levelR_ * 0.9);
        readPeaks();
        engine_.collectGarbage();
        emit changed();
        return;
    }
    const qint64 now = clock_.nsecsElapsed();
    owed_ += double(now - last_) * 1e-9 * sampleRate_;
    last_ = now;
    double peakL = 0, peakR = 0;
    while (owed_ >= block_)
    {
        owed_ -= block_;
        float* out[2] = { left_.data(), right_.data() };
        phase::NoteBlock nb { notes_.data(), (int) notes_.size(), 0 };
        engine_.process(out, 2, block_, nb);
        for (int i = 0; i < block_; ++i)
        {
            peakL = std::max(peakL, (double) std::abs(left_[(size_t) i]));
            peakR = std::max(peakR, (double) std::abs(right_[(size_t) i]));
        }
    }
    deliverActivity();
    level_ = std::max(std::max(peakL, peakR), level_ * 0.9);
    levelL_ = std::max(peakL, levelL_ * 0.9);
    levelR_ = std::max(peakR, levelR_ * 0.9);
    readPeaks();
    engine_.collectGarbage();
    emit changed();
}

#include "EngineController.moc"

void EngineController::refreshSettings()
{
    settings_ = js_.evaluate("phase.settings.get()").toVariant().toMap();
    engine_.setOutputLevel((float) settings_.value("outputLevel", 1.0).toDouble());
    if (audio_) audio_->metronome.on = settings_.value("metronome").toBool();
    emit settingsChanged();
}

void EngineController::setSetting(const QString& key, const QVariant& value)
{
    if (!logic_) return;
    QJSValue patch = js_.newObject();
    // (an object made in the window belongs to the window's JavaScript engine: as plain data it can go to this one)
    patch.setProperty(key, js_.toScriptValue(value.userType() == qMetaTypeId<QJSValue>() ? value.value<QJSValue>().toVariant() : value));
    js_.evaluate("phase.settings.set").call({ patch });
    refreshSettings();
}

void EngineController::resetSettings()
{
    if (!logic_) return;
    js_.evaluate("phase.settings.reset()");
    refreshSettings();
}

QVariantMap EngineController::audioInfo()
{
    QVariantMap o;
    if (!audio_) return o;
    auto& dm = audio_->manager();
    QVariantList types;
    for (auto* t : dm.getAvailableDeviceTypes())
    {
        t->scanForDevices();
        QVariantList names;
        for (const auto& n : t->getDeviceNames(false)) names << QString::fromStdString(n.toStdString());
        types.append(QVariantMap { { "driver", QString::fromStdString(t->getTypeName().toStdString()) }, { "devices", names } });
    }
    o["types"] = types;
    o["driver"] = QString::fromStdString(dm.getCurrentAudioDeviceType().toStdString());
    if (auto* d = dm.getCurrentAudioDevice())
    {
        QVariantList rates, sizes;
        for (double r : d->getAvailableSampleRates()) rates << r;
        for (int b : d->getAvailableBufferSizes()) sizes << b;
        o["device"] = QString::fromStdString(d->getName().toStdString());
        o["sampleRate"] = d->getCurrentSampleRate();
        o["bufferSize"] = d->getCurrentBufferSizeSamples();
        o["sampleRates"] = rates;
        o["bufferSizes"] = sizes;
        o["latencyMs"] = 1000.0 * (d->getOutputLatencyInSamples() + d->getCurrentBufferSizeSamples()) / std::max(1.0, d->getCurrentSampleRate());
    }
    return o;
}

QVariantMap EngineController::setAudio(const QVariantMap& c)
{
    if (!audio_) return {};
    auto& dm = audio_->manager();
    const juce::String driver = c.value("driver").toString().toStdString();
    if (driver.isNotEmpty() && driver != dm.getCurrentAudioDeviceType()) dm.setCurrentAudioDeviceType(driver, true);
    auto setup = dm.getAudioDeviceSetup();
    const juce::String device = c.value("device").toString().toStdString();
    if (device.isNotEmpty()) setup.outputDeviceName = device;
    setup.inputDeviceName = {};
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    if (const double sr = c.value("sampleRate").toDouble(); sr > 0) setup.sampleRate = sr;
    if (const int bs = c.value("bufferSize").toInt(); bs > 0) setup.bufferSize = bs;
    const juce::String error = dm.setAudioDeviceSetup(setup, true);
    if (logic_) refreshFromLogic(); // sample-rate dependent state (reverb impulses) is rebuilt for the new rate
    QVariantMap info = audioInfo();
    if (error.isNotEmpty()) info["error"] = QString::fromStdString(error.toStdString());
    emit changed();
    return info;
}

QString EngineController::defaultLogic() const
{
    const QString dir = QCoreApplication::applicationDirPath();
    for (const QString& p : { dir + "/logic.js", dir + "/../share/phase/logic.js" })
        if (QFile::exists(p)) return QDir::cleanPath(p);
    return {};
}

QString EngineController::readTextFile(const QUrl& file) const
{
    QFile f(file.toLocalFile());
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

QString EngineController::writeTextFile(const QUrl& file, const QString& text) const
{
    QFile f(file.toLocalFile());
    if (!f.open(QIODevice::WriteOnly)) return "Could not write " + f.fileName();
    f.write(text.toUtf8());
    return {};
}

bool EngineController::masterTelemetry(std::array<int, 128>& scope, std::array<int, 64>& spectrum)
{
    if (!audio_ || !audio_->running()) return false;
    std::array<float, phase::MasterAnalyser::kFftSize> td {};
    audio_->copyRecent(td.data(), (int) td.size());
    phase::MasterTelemetry t;
    analyser_.analyse(td.data(), audio_->sampleRate(), t);
    scope = t.scope;
    spectrum = t.spectrum;
    return true;
}
