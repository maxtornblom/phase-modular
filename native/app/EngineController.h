// Owns the engine for the prototype. Step 2: no audio device yet, a timer pulls blocks in real time so the
// transport, activity events and meters run; step 3 replaces the timer with the audio device callback.
#pragma once

#include "AudioOut.h"

#include <phase/Engine.h>

#include <atomic>
#include <thread>
#include "MasterAnalyser.h"
#include <QElapsedTimer>
#include <QJSEngine>
#include <QSettings>
#include <QObject>
#include <QPointF>
#include <QtQml/qqmlregistration.h>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include "PatchLoader.h"

#include <deque>
#include <QHash>
#include <QSet>
#include <functional>
#include <memory>
#include <tuple>
#include <vector>

class EngineController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_NAMED_ELEMENT(Engine)
    Q_PROPERTY(QString patchPath READ patchPath WRITE setPatchPath)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(int step READ step NOTIFY changed)
    Q_PROPERTY(double level READ level NOTIFY changed)
    Q_PROPERTY(double levelL READ levelL NOTIFY changed) // per-channel decaying peaks (stereo); level = max of both
    Q_PROPERTY(double levelR READ levelR NOTIFY changed)
    Q_PROPERTY(int events READ events NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString audio READ audioText NOTIFY changed)
    Q_PROPERTY(QString lastRun READ lastRun NOTIFY changed)
    Q_PROPERTY(QVariantList racks READ racks NOTIFY racksChanged)
    Q_PROPERTY(QString rackView READ rackView NOTIFY racksChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QString exportStatus READ exportStatus NOTIFY exportChanged)
    Q_PROPERTY(bool exportBusy READ exportBusy NOTIFY exportChanged)
    Q_PROPERTY(QVariantList notes READ notes NOTIFY notesChanged)
    Q_PROPERTY(QVariantMap globals READ globals NOTIFY globalsChanged)
    Q_PROPERTY(QVariantMap harmony READ harmony NOTIFY harmonyChanged)
    Q_PROPERTY(QVariantMap arrange READ arrange NOTIFY arrangeChanged)
    Q_PROPERTY(QVariantMap mixer READ mixer NOTIFY mixerChanged)
    Q_PROPERTY(QVariantMap master READ master NOTIFY masterChanged)
    Q_PROPERTY(double peak READ peak NOTIFY changed)
    Q_PROPERTY(double reduction READ reduction NOTIFY changed)
    Q_PROPERTY(int voices READ voices NOTIFY changed)
    Q_PROPERTY(double sampleRate READ sampleRate NOTIFY changed)
    Q_PROPERTY(double latencyMs READ latencyMs NOTIFY changed)
    Q_PROPERTY(int xruns READ xruns NOTIFY changed)
    Q_PROPERTY(bool hasChain READ hasChain NOTIFY racksChanged)
    Q_PROPERTY(bool hasLogic READ hasLogic NOTIFY logicLoaded)
    Q_PROPERTY(QString logicPath READ logicPath WRITE setLogicPath)
    Q_PROPERTY(QVariantList layout READ layout NOTIFY structureChanged)
    Q_PROPERTY(QVariantList cables READ cables NOTIFY structureChanged)

public:
    explicit EngineController(QObject* parent = nullptr);
    ~EngineController() override;
    bool load(const QString& path);

    QVariantList racks() const { return racks_; }
    QString rackView() const { return rackView_; }
    QVariantMap harmony() const { return harmony_; }
    QVariantMap globals() const { return globals_; }
    QVariantList notes() const { return rackNotes_; }
    /** Peak of a mixer channel (track id, `rest` or `rack:<id>`): x = left, y = right, linear, decaying as levelL / levelR, 0 when stopped. */
    Q_INVOKABLE QPointF channelPeak(const QString& id) const { return playing_ ? peaks_.value(id) : QPointF(); }
    /** Live meter of a module (compressor: gain reduction in dB, LFO: -1..1); 0 for modules without one. */
    Q_INVOKABLE double meter(const QString& id) const { return quiet_.contains(id) ? 0.0 : meters_.value(id, 0.0); }
    QVariantMap arrange() const { return arrange_; }
    /** Calls a pure function of the logic bundle, e.g. call("arrangement.placeClip", [clips, clip]), and returns its result. */
    Q_INVOKABLE QVariant call(const QString& path, const QVariantList& args);
    QVariantMap mixer() const { return mixer_; }
    QVariantMap master() const { return master_; }
    double peak() const { return peak_; }
    /** Scope (128 values, -127..127) and spectrum (64 bands, 0..255) of what is playing, as the web app's level display. False when nothing runs. */
    bool masterTelemetry(std::array<int, 128>& scope, std::array<int, 64>& spectrum);
    double reduction() const { return engine_.masterReduction(); }
    /** What a module sounds like now (see Engine::moduleScope); nothing for one that is off or resting. */
    quint64 moduleScope(const QString& id, size_t want, std::vector<std::pair<float, float>>& out) const
    {
        const quint64 head = engine_.moduleScope(id.toStdString(), want, out);
        if (quiet_.contains(id)) std::fill(out.begin(), out.end(), std::pair<float, float> { 0.0f, 0.0f });
        return head;
    }
    /** The highest it was in its newest `columns`. */
    Q_INVOKABLE double moduleNow(const QString& id, int columns) const
    {
        std::vector<std::pair<float, float>> c;
        moduleScope(id, (size_t) std::max(1, columns), c);
        double most = 0;
        for (const auto& [lo, hi] : c) most = std::max({ most, (double) hi, -(double) lo });
        return most;
    }
    int voices() const { return engine_.activeVoices(); }
    double sampleRate() const { return audio_ ? audio_->sampleRate() : 0; }
    double latencyMs() const { return audio_ && audio_->sampleRate() > 0 ? 1000.0 * audio_->blockSize() / audio_->sampleRate() : 0; }
    int xruns() const { return audio_ ? audio_->xruns() : 0; }
    bool hasChain() const { return hasChain_; }
    bool hasLogic() const { return logic_; }
    QString logicPath() const { return logicPath_; }
    void setLogicPath(const QString& p)
    {
        logicPath_ = p;
        if (!p.isEmpty()) loadLogic(p);
    }
    QString patchPath() const { return path_; }
    void setPatchPath(const QString& p)
    {
        path_ = p;
        if (!p.isEmpty()) load(p);
    }

    /** Opens the default audio output; without it the controller pulls blocks on a timer (silent, for --check). */
    Q_INVOKABLE bool openAudio();
    QString audioText() const;
    QString lastRun() const { return lastRun_; }

    /** Loads the TypeScript logic bundle (scripts/bundle-logic.mjs) into the JavaScript engine and shows its patch. */
    /** The logic bundle that ships with the app (next to the program, or in ../share/phase), "" when none is found. */
    Q_INVOKABLE QString defaultLogic() const;
    Q_INVOKABLE bool loadLogic(const QString& bundlePath);
    /** Runs JavaScript in the logic engine (an action such as "phase.actions.randomizeAll('acid')"), then shows the
     *  patch it produced. Returns an error text, empty on success. */
    Q_INVOKABLE QString run(const QString& js);
    /** Evaluates JavaScript in the logic engine and returns the value (lists and objects become QVariant). */
    Q_INVOKABLE QVariant eval(const QString& js) { return js_.evaluate(js).toVariant(); }

    /** A module's stored knob values {param: value}. */
    Q_INVOKABLE QVariantMap valuesOf(const QString& id) const { return values_.value(id).toMap(); }
    /** Sets one parameter through the logic (undo/redo included); only that knob's signal fires, nothing is rebuilt. */
    /** A module's step pattern, {} when it has none. */
    Q_INVOKABLE QVariantMap patternOf(const QString& id) const { return patterns_.value(id).toMap(); }
    /** Runs one action by name with arguments, e.g. act("toggleDrumStep", [id, "kick", 4]); then shows the result. */
    Q_INVOKABLE void act(const QString& fn, const QVariantList& args);
    Q_INVOKABLE void setParam(const QString& id, const QString& key, const QVariant& value);

    Q_INVOKABLE void log(const QString& s) { QTextStream(stdout) << s << "\n"; } // debugging from QML

    /** Loads the autosaved patch, if there is one. Returns false when there is none (or it is unreadable). */
    Q_INVOKABLE bool restoreAutosave();
    /** Keeps the rack for the first start after an update to `version` (apart from the autosave, which every window writes). False: it could not be saved. */
    Q_INVOKABLE bool saveForUpdate(const QString& version);
    /** That first start: takes the rack back, once. False when there is none. */
    Q_INVOKABLE bool resumeAfterUpdate();
    /** The update did not happen: forgets the rack kept for it. */
    Q_INVOKABLE void dropUpdate();
    Q_INVOKABLE void releaseAudio();
    /** Writes the patch as a .phase.json file / reads one into the rack. Both return an error text, empty on success. */
    Q_INVOKABLE QString saveFile(const QUrl& file);
    Q_INVOKABLE QString openFile(const QUrl& file);
    /** Plain text files for the QML dialogs (style import/export): the text, or empty when it cannot be read / an error text. */
    Q_INVOKABLE QString readTextFile(const QUrl& file) const;
    Q_INVOKABLE QString writeTextFile(const QUrl& file, const QString& text) const;
    Q_INVOKABLE void newPatch() { act("newPatch", {}); }

    /** Export (EngineExport.cpp): `bars` < 0 renders the whole song. Rendering runs on a thread; progress is in exportStatus. */
    Q_INVOKABLE void exportMix(const QUrl& file, int bars, int bits = 16);
    Q_INVOKABLE void exportStems(const QUrl& dir, int bars, int bits = 16, bool racks = false);
    Q_INVOKABLE QString exportMidi(const QUrl& file, int bars);
    Q_INVOKABLE void cancelExport() { exportCancel_ = true; }
    QString exportStatus() const { return exportStatus_; }
    bool exportBusy() const { return exportBusy_; }

    /** App settings (the TypeScript settings store, kept in QSettings through the localStorage shim). */
    QVariantMap settings() const { return settings_; }
    /** Headless tools (--render) turn this off so they never replace the user's autosaved rack. */
    /** Non-zero: every export renders with this seed (the engine's live random extras), for reproducible test renders. */
    void setExportSeed(uint64_t s) { exportSeed_ = s; }
    /** While a rack plays, render a few candidates for the next Random press in the background and keep the best one. */
    Q_INVOKABLE void setAuditions(bool on);
    Q_INVOKABLE void expectStyle(const QString& genre);   // the mouse is over this style's tab: have a good take ready
    /** Headless: the same choice for the next Random press, made right now. Returns the best penalty (-1 = none). */
    double auditionNow(int candidates, uint32_t firstSeed);
    Q_INVOKABLE void setAutosaveAllowed(bool on) { autosaveAllowed_ = on; if (!on) autosaveTimer_.stop(); }
    Q_INVOKABLE void setSetting(const QString& key, const QVariant& value);
    Q_INVOKABLE void resetSettings();
    /** Audio devices: {types: [{driver, devices}], driver, device, sampleRate, bufferSize, sampleRates, bufferSizes, latencyMs, error}. */
    Q_INVOKABLE QVariantMap audioInfo();
    Q_INVOKABLE QVariantMap setAudio(const QVariantMap& choice);

    Q_INVOKABLE void play(bool resume = false);   // resume: carry on from where stop() left off
    Q_INVOKABLE void stop();

    bool playing() const { return playing_; }
    int step() const { return (int) engine_.transport().step; }
    double level() const { return level_; }
    double levelL() const { return levelL_; }
    double levelR() const { return levelR_; }
    int events() const { return events_; }
    QString status() const { return status_; }
    QVariantList layout() const { return layout_; }
    QVariantList cables() const { return cables_; }

signals:
    void changed();
    /** The modules or cables changed: the QML rack models are rebuilt (not on knob turns or on every tick). */
    void structureChanged();
    void fitRequested();   // the logic asks to show the whole rack (Random, another rack, a loaded patch); comes after everything else has changed
    /** The TypeScript logic bundle finished loading (what the genre chips and module list are built from). */
    void logicLoaded();
    /** The rack tabs, the rack on screen or the master chain's existence changed. */
    void racksChanged();
    /** The chord progression or bars per chord changed. */
    void harmonyChanged();
    /** The export progress text or busy flag changed. */
    void exportChanged();
    /** An app setting changed. */
    void settingsChanged();
    /** BPM, swing, groove, key, scale or genre changed. */
    void globalsChanged();
    /** The notes on the rack on screen changed. */
    void notesChanged();
    /** The Mixer strips changed (a part added or removed, on/off, solo, variations). */
    void mixerChanged();
    /** The Arrange clips, sections, loop or playback mode changed. */
    void arrangeChanged();
    /** The master volume or master bus values changed. */
    void masterChanged();
    /** A module did something (a step played, a beat ticked) at the moment it sounds. */
    void activity(const QString& id, double value);
    /** A module fell silent (off, solo, a muted section): it shows no activity until it sounds again. */
    void quieted(const QString& id);
    /** A knob value changed (a drag, undo, a new random rack that kept the same modules...). */
    void paramChanged(const QString& id, const QString& key, const QVariant& value);
    /** A step pattern changed (a step toggled, a new pattern rolled). */
    void patternChanged(const QString& id, const QVariantMap& pattern);
    /** A module was moved (a drag, undo of a move): its new rack position. */
    void positionChanged(const QString& id, double x, double y);

private:
    void pump();
    bool show(const LoadedPatch& p);
    bool refreshFromLogic();

    void installStorage();
    void scheduleAutosave();
    void autosaveNow();

    QJSEngine js_;
    QTimer autosaveTimer_;
    QString lastRun_;
    bool logic_ = false;
    void deliverActivity();
    void readPeaks();
    void updateQuiet();

    std::deque<phase::ActivityOut> pending_; // events scheduled ahead of the audio; released when their time comes

    phase::Engine engine_;
    std::unique_ptr<AudioOut> audio_;
    QString audioError_;
    QTimer timer_;
    QElapsedTimer clock_;
    double sampleRate_ = 48000;
    int block_ = 256;
    double owed_ = 0; // frames the engine still has to render to catch up with real time
    qint64 last_ = 0;
    std::vector<float> left_, right_;
    std::vector<phase::NoteOut> notes_;
    bool playing_ = false;
    double level_ = 0, levelL_ = 0, levelR_ = 0;
    int events_ = 0;
    QString status_ = "no patch";
    QString path_;
    QString logicPath_;
    QVariantList layout_;
    LoadedPatch shown_; // the last patch from the logic: what a live text leaves out is taken from here
    QVariantList cables_;
    QVariantMap values_;
    QVariantMap patterns_;
    QVariantMap positions_;
    QVariantList racks_;
    QVariantMap harmony_;
    QVariantMap settings_;
    bool autosaveAllowed_ = true;

    // auditions for the next Random press (EngineAudition.cpp)
    struct Audition;
    struct AuditionWork;
    void scheduleAudition();
    void startAudition();
    void makeCandidate();
    std::function<void()> auditionWorker(Audition* job);
    void give(Audition* job, AuditionWork&& work);
    void heard(Audition* job, uint32_t seed, double penalty);
    void heardStem(Audition* job, size_t index, double lufs);
    void checkMix(Audition* job);
    void heardMix(Audition* job, double lufs, double penalty);
    void auditionReady(Audition* job);
    QJSValue stemLevels(const std::vector<std::tuple<QString, bool, double>>& stems);
    double bpm_ = 120;
    QString expected_;               // the style under the mouse
    QTimer auditionTimer_;
    bool auditions_ = false;
    std::shared_ptr<Audition> audition_;
    uint64_t exportSeed_ = 0;
    void refreshSettings();
    QString exportStatus_;
    bool exportBusy_ = false;
    std::atomic<bool> exportCancel_{false};
    std::thread exportThread_;
    void runExport(std::vector<std::pair<QString, phase::PatchSnapshot>> jobs, int bars, int bits);
    QVariantMap globals_;
    phase::MasterAnalyser analyser_;
    QVariantList rackNotes_;
    QHash<QString, double> meters_;
    QHash<QString, QPointF> peaks_; // by mixer channel
    // modules that make no sound (src/engine-client/quiet.ts); quiet_ is the set in force at songBar_
    QSet<QString> alwaysQuiet_, quiet_;
    std::vector<std::pair<int, QSet<QString>>> quietParts_; // bars, ids
    int songBar_ = -1; // bar of the song being heard, -1 before the first one
    QVariantMap arrange_;
    QVariantMap mixer_;
    QVariantMap master_;
    double peak_ = 0;
    QString rackView_ = "main";
    bool hasChain_ = false; // module id -> {x, y}
    int fitTick_ = 0;
    QByteArray structure_; // layout + cables as last shown; the QML models are only rebuilt when this changes
};
