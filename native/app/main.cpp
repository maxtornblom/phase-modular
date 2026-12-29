// The PHASE app: Qt Quick UI over the native engine. Usage: phase [patch.json] [--check]
//   --shot=file.png   render the window after 1.5 s, save it and exit (works with QT_QPA_PLATFORM=offscreen)
//   --play            start playing as soon as the window is up (with --shot: the picture shows the rack playing)
//   --fps=N           measure the frame rate for N seconds (forces a redraw every frame, like the web test's rAF loop),
//                     print per-second fps / slow frames and the process CPU use, then exit. Combine with --play and --pan.
//   --logic=bundle.js start from the TypeScript logic bundle (randomise "acid") instead of a patch file
//   --drag-test       after 1 s simulate a mouse drag on the first knob and wheel/drag on the rack; print what changed, exit
//   --arrange-test    with --panels=arrange and an auto-arranged song: drag/delete clips and set a loop with simulated mouse events
//   --multiselect-test  (with --fresh) marquee, Shift-click, group drag, Ctrl+A/F/Ctrl+D/Delete on a rack built here
//   --cable-hover-test  (with --fresh) hovering a cable lights the jacks at both ends (objectName "jack-hot"); its menu goes to either end; --shot-menu= / --shot-lit=file.png save both
//   --automation-test (with --fresh --panels=racks,arrange) right-click a knob, Automate, then add / drag / delete points on the lane; --shot-menu=file.png saves the knob menu
//   --mixer-test      with --panels=mixer: fader, pan, EQ, knobs, reset, solo, meters and rack strips with a simulated mouse, checked against the logic
//   --hands-test      the hand and the song on the same knob, double-clicks that slip, keys and hidden views
//   --mixer-shots=X   with --panels=mixer and a rack from --run: X-plain.png, X-open.png, X-racks.png, taken while it plays
//   --selftest        does this program start on this computer? Loads the logic and the window without showing it, prints its version, exits (the updater asks a new version this)
//   --check   headless (add --audio to play through the sound card): load the patch, play 3 s through the engine, print step/events/level, exit 0 if it ran.
#include "EngineController.h"
#include "Updater.h"

#include <juce_events/juce_events.h>

#include <QJsonDocument>
#include <QJsonObject>
#include <QCoreApplication>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>
#include <algorithm>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QTest>
#include <QTextStream>
#include <memory>
#include <QDir>
#include <cmath>
#include <QFileInfo>
#include <QElapsedTimer>
#ifdef _WIN32
#include <ctime>
#else
#include <sys/resource.h>
#endif
#include <QTimer>
#include <QWheelEvent>
#include <set>

// Finds an item by objectName through the visual tree (QML-created items are not always QObject children of their visual parent).
static QQuickItem* findItem(QQuickItem* root, const QString& name)
{
    if (root->objectName() == name) return root;
    for (QQuickItem* c : root->childItems())
        if (QQuickItem* f = findItem(c, name)) return f;
    return nullptr;
}

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName("PHASE");
    QCoreApplication::setApplicationName("PHASE Qt");
    QCoreApplication::setApplicationVersion(PHASE_APP_VERSION);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QQuickWindow::setTextRenderType(QQuickWindow::CurveTextRendering);   // glyphs drawn as curves: sharp at any rack zoom
#endif
    QGuiApplication::setDesktopFileName("phase");   // matches phase.desktop, so the taskbar shows the installed icon
    QGuiApplication::setWindowIcon(QIcon(":/phase.svg"));
    for (const char* f : { "Regular", "Medium", "SemiBold", "Bold" }) QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/Inter-%1.ttf").arg(f));
    { QFont f = app.font(); f.setFamily("Inter"); app.setFont(f); }
    // JUCE's audio layer expects a message manager; Qt owns the event loop, so this thread is its message thread.
    // JUCE's own queue is not pumped (only device-change notifications use it; a later step can pump it if needed).
    juce::MessageManager::getInstance()->setCurrentThreadAsMessageThread();
    const QStringList args = app.arguments();
    // --render=dir --logic=bundle.js [--genres=a,b] [--takes=N] [--bars=N]: headless, randomise each genre N times and
    // export every take as dir/<genre>-<n>.wav; --seed=N makes the takes reproducible. through the master (the same offline render as the Export dialog)
    QString renderDir;
    for (const QString& a : args)
        if (a.startsWith("--render=")) renderDir = a.mid(9);
    if (!renderDir.isEmpty())
    {
        QString logic, genres, after;
        int takes = 1, bars = 16, seed = 0; int auditions = 0;
        for (const QString& a : args)
        {
            if (a.startsWith("--logic=")) logic = a.mid(8);
            if (a.startsWith("--genres=")) genres = a.mid(9);
            if (a.startsWith("--audition=")) auditions = a.mid(11).toInt();
            if (a.startsWith("--takes=")) takes = std::max(1, a.mid(8).toInt());
            if (a.startsWith("--bars=")) bars = std::max(1, a.mid(7).toInt());
            if (a.startsWith("--seed=")) seed = a.mid(7).toInt();
            if (a.startsWith("--js=")) after = a.mid(5);   // run after each randomise (experiments: pan a part, change the master)
        }
        EngineController c;
        c.setAutosaveAllowed(false);   // the renders must not replace the user's autosaved rack
        if (!c.loadLogic(logic)) { QTextStream(stderr) << "logic failed: " << c.status() << "\n"; return 2; }
        QDir().mkpath(renderDir);
        QStringList jobs;
        for (const QString& g : genres.split(',', Qt::SkipEmptyParts))
            for (int n = 1; n <= takes; ++n) jobs << g + "|" + QString::number(n);
        int next = 0, failed = 0;
        std::function<void()> step = [&] {
            if (next >= jobs.size()) { app.exit(failed ? 1 : 0); return; }
            const QStringList j = jobs[next++].split('|');
            if (seed)   // --seed: take n of a genre is the same rack every run (Math.random drives the generators)
            {
                const uint32_t s = (uint32_t) seed * 7919u + [&] { uint32_t h = 2166136261u; for (QChar ch : j[0]) h = (h ^ ch.unicode()) * 16777619u; return h; }() + (uint32_t) j[1].toInt() * 104729u;
                c.run(QString("Math.random = (function (a) { return function () { a |= 0; a = a + 0x6D2B79F5 | 0; let t = Math.imul(a ^ a >>> 15, 1 | a); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296 } })(%1)").arg(s));
                c.setExportSeed(s);
            }
            if (auditions > 0)   // --audition=N: as in the app, the best of N seeds (the first press only sets the style)
            {
                c.run("phase.actions.randomizeAll('" + j[0] + "')");
                c.auditionNow(auditions, (uint32_t) seed * 31u + (uint32_t) j[1].toInt() * 1009u);
            }
            const QString err = c.run("phase.actions.randomizeAll('" + j[0] + "')");
            if (!err.isEmpty()) { QTextStream(stderr) << j[0] << ": " << err << "\n"; ++failed; QTimer::singleShot(0, step); return; }
            if (!after.isEmpty()) { const QString e2 = c.run(after); if (!e2.isEmpty()) QTextStream(stderr) << "--js: " << e2 << "\n"; }
            const QString file = QDir(renderDir).filePath(j[0] + "-" + j[1] + ".wav");
            {   // the rack next to its render, so a take can be opened in the app
                QFile pf(QDir(renderDir).filePath(j[0] + "-" + j[1] + ".json"));
                if (pf.open(QIODevice::WriteOnly)) pf.write(c.eval("phase.serialize()").toString().toUtf8());
            }
            c.exportMix(QUrl::fromLocalFile(file), bars, 16);
            auto conn = std::make_shared<QMetaObject::Connection>();
            *conn = QObject::connect(&c, &EngineController::exportChanged, [&, conn, file] {
                if (c.exportBusy()) return;
                QObject::disconnect(*conn);
                QTextStream(stdout) << file << ": " << c.exportStatus() << "\n";
                if (c.exportStatus() != "Saved") ++failed;
                QTimer::singleShot(0, step);
            });
        };
        QTimer::singleShot(0, step);
        return app.exec();
    }
    if (args.contains("--check"))
    {
        EngineController c;
        if (args.contains("--audio") && !c.openAudio()) QTextStream(stderr) << c.audioText() << "\n";
        QString path;
        for (const QString& a : args.mid(1))
            if (!a.startsWith("--")) path = a;
        QString logic;
        for (const QString& a : args)
            if (a.startsWith("--logic=")) logic = a.mid(8);
        if (!logic.isEmpty())
        {
            const bool ok = c.loadLogic(logic) && c.run("phase.actions.randomizeAll('acid')").isEmpty();
            // a knob turn must change one value, fire one paramChanged and not rebuild the rack models
            if (ok)
            {
                int structure = 0, params = 0;
                QObject::connect(&c, &EngineController::structureChanged, [&] { ++structure; });
                QObject::connect(&c, &EngineController::paramChanged, [&] { ++params; });
                const QVariantList layout = c.layout();
                for (const QVariant& lv : layout)
                {
                    const QVariantMap m = lv.toMap();
                    for (const QVariant& pv : m["params"].toList())
                    {
                        const QVariantMap p = pv.toMap();
                        if (p["kind"].toString() != "knob") continue;
                        const double target = p["min"].toDouble() + 0.37 * (p["max"].toDouble() - p["min"].toDouble());
                        c.setParam(m["id"].toString(), p["id"].toString(), target);
                        const double got = c.valuesOf(m["id"].toString())[p["id"].toString()].toDouble();
                        QTextStream(stdout) << "knob " << m["type"].toString() << "." << p["id"].toString() << " -> " << got << " (wanted " << target << "), paramChanged " << params << ", rebuilt " << structure << "\n";
                        c.run("phase.actions.undo()");
                        QTextStream(stdout) << "  after undo: " << c.valuesOf(m["id"].toString())[p["id"].toString()].toDouble() << ", paramChanged " << params << ", rebuilt " << structure << "\n";
                        break;
                    }
                    if (params > 0) break;
                }
            }
            if (ok)
            {
                c.act("addRack", {});
                QTextStream(stdout) << "addRack -> racks " << c.racks().size() << ", showing " << c.rackView() << "\n";
                c.act("showRack", { "main" });
                c.act("openMasterChain", {});
                const int before = c.layout().size();
                c.act("addModule", { "lowpass", 300, 100 });
                int inMaster = 0;
                for (const QVariant& m : c.layout()) inMaster += m.toMap()["rack"].toString() == "master";
                QTextStream(stdout) << "master chain -> showing " << c.rackView() << ", hasChain " << c.hasChain() << ", modules " << before << " -> " << c.layout().size() << " (" << inMaster << " in the chain)\n";
                c.act("showRack", { "main" });
            }
            for (const char* js : { "phase.actions.randomizeAll('techno')", "phase.actions.variation()", "phase.actions.undo()", "phase.actions.rollPart('bass','replace')" })
            {
                if (!ok) break;
                const QString err = c.run(js);
                QTextStream(stdout) << (err.isEmpty() ? c.lastRun() : "error: " + err) << "\n";
            }
            if (!ok)
            {
                QTextStream(stderr) << "logic failed: " << c.status() << "\n";
                return 2;
            }
        }
        else if (!c.load(path))
        {
            QTextStream(stderr) << "load failed: " << c.status() << "\n";
            return 2;
        }
        c.play();
        QTimer::singleShot(3000, &app, [&] {
            QTextStream(stdout) << c.audioText() << " | " << c.status() << " | step " << c.step() << " events " << c.events() << " level " << c.level() << "\n";
            c.stop();
            if (c.hasLogic())
            {
                // file save/open and autosave restore through the logic
                const int n = c.layout().size();
                const QUrl tmp = QUrl::fromLocalFile(QDir::temp().filePath("phase-qt-check.json"));
                const QString e1 = c.saveFile(tmp);
                c.newPatch();
                const int cleared = c.layout().size();
                const QString e2 = c.openFile(tmp);
                QTextStream(stdout) << "save/open: " << n << " modules -> New: " << cleared << " -> Open: " << c.layout().size() << (e1.isEmpty() && e2.isEmpty() ? "" : " ERROR " + e1 + e2) << "\n";
                c.newPatch();
                const bool restored = c.restoreAutosave();
                QTextStream(stdout) << "autosave restore: " << restored << ", modules " << c.layout().size() << "\n";
            }
            // notes and saved parts/racks through the logic
            c.act("notes.add", { 100, 100, "hello" });
            const int noteCount = c.notes().size();
            c.call("snippets.saveRack", { "check rack" });
            const int before = c.layout().size();
            c.act("snippets.add", { "check rack", 40, 40 });
            QTextStream(stdout) << "notes: " << noteCount << " note(s); saved rack added: modules " << before << " -> " << c.layout().size() << "\n";
            {   // rack file: write the rack to a file, read it back and add it again
                const QString text = c.eval("phase.snippets.rackFileText()").toString();
                const QUrl f = QUrl::fromLocalFile(QDir::temp().filePath("phase-check.rack.json"));
                const QString werr = c.writeTextFile(f, text);
                const int b0 = c.layout().size();
                c.act("snippets.addRackFileText", { c.readTextFile(f), 60, 60 });
                QTextStream(stdout) << "rack file: " << text.size() << " bytes " << werr << ", modules " << b0 << " -> " << c.layout().size() << "\n";
                if (c.layout().size() <= b0) return app.exit(5);
            }
            c.call("snippets.remove", { "check rack" });
            const int code = c.step() > 0 && c.events() > 0 && noteCount == 1 && c.layout().size() > before ? 0 : 1;
            if (!c.hasLogic()) return app.exit(code);
            // export: a 2-bar mix, the stems and a MIDI file, written to a temp folder
            QDir dir(QDir::temp().filePath("phase-qt-export"));
            dir.removeRecursively();
            dir.mkpath(".");
            c.act("randomizeAll", { "acid" });
            c.exportMix(QUrl::fromLocalFile(dir.filePath("mix.wav")), 2, 24);
            auto* poll = new QTimer(&app);
            auto stage = std::make_shared<int>(0);
            QObject::connect(poll, &QTimer::timeout, &app, [&c, &app, poll, dir, code, stage]() mutable {
                if (c.exportBusy()) return;
                if (*stage == 0)
                {
                    QFile wf(dir.filePath("mix.wav")); wf.open(QIODevice::ReadOnly); const QByteArray head = wf.read(48);
                    QTextStream(stdout) << "export mix: " << c.exportStatus() << ", " << QFileInfo(dir.filePath("mix.wav")).size() << " bytes, " << (int) (quint8) head[34] << "-bit\n";
                    *stage = 1;
                    c.exportStems(QUrl::fromLocalFile(dir.path()), 1);
                    return;
                }
                if (*stage == 1)
                {
                    // a 4-bar fade-in on the first clip of every part: the first bar must be quieter than the fifth
                    *stage = 2;
                    c.run("phase.song.autoArrangeSong()");
                    c.run("(function(){var l=JSON.parse(phase.snapshotJson()).arrange.lanes;var refs=[];Object.keys(l).forEach(function(t){refs.push({track:t,start:l[t][0].start});});phase.song.setClipsFade(refs,{fadeIn:4});phase.song.setSongEnabled(true);})()");
                    c.exportMix(QUrl::fromLocalFile(dir.filePath("fade.wav")), -1, 16);
                    return;
                }
                {
                    QFile wf(dir.filePath("fade.wav")); wf.open(QIODevice::ReadOnly);
                    const QByteArray d = wf.readAll().mid(44);
                    auto rms = [&](int bar) { const int per = (int) (48000 * 4 * (60.0 / std::max(1, c.globals()["bpm"].toInt())) * 2); double s = 0; int n = 0; const qint16* p = (const qint16*) d.constData(); const int total = (int) d.size() / 2; for (int i = bar * per; i < (bar + 1) * per && i < total; ++i, ++n) s += (double) p[i] * p[i]; return n ? std::sqrt(s / n) : 0.0; };
                    QTextStream(stdout) << "fade-in: bar 1 rms " << rms(0) << ", bar 4 rms " << rms(3) << "\n";
                    if (!(rms(0) < rms(3))) { QTextStream(stdout) << "FADE FAILED\n"; return app.exit(4); }
                }
                const QStringList wavs = dir.entryList({"phase-*.wav"});
                const QString err = c.exportMidi(QUrl::fromLocalFile(dir.filePath("song.mid")), 2);
                QTextStream(stdout) << "export stems: " << c.exportStatus() << ", " << wavs.size() << " files; midi " << QFileInfo(dir.filePath("song.mid")).size() << " bytes " << err << "\n";
                const bool ok = QFileInfo(dir.filePath("mix.wav")).size() > 1000 && !wavs.isEmpty() && QFileInfo(dir.filePath("song.mid")).size() > 20;
                app.exit(ok ? code : 3);
            });
            poll->start(100);
        });
        return app.exec();
    }

    if (args.contains("--selftest"))
    {
        std::thread([] { std::this_thread::sleep_for(std::chrono::seconds(60)); std::_Exit(2); }).detach();   // (the installer waits for the answer)
        EngineController c;
        QQmlEngine qml;
        QQmlComponent window(&qml);
        window.loadFromModule("Phase", "Main");   // (loaded, not created: no window, no sound)
        const QString logic = c.defaultLogic();
        const bool ok = !logic.isEmpty() && c.loadLogic(logic) && window.isReady();
        QTextStream(ok ? stdout : stderr) << "PHASE " << app.applicationVersion() << (ok ? " ok" : " cannot start: " + window.errorString() + c.status()) << "\n";
        std::fflush(nullptr);
        std::_Exit(ok ? 0 : 1);   // (the answer is given: how the program closes is not the question)
    }
    if (std::none_of(args.begin() + 1, args.end(), [](const QString& a) { return a.startsWith("--"); }) && Updater::atStart()) return 0;

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Phase", "Main");
    if (args.contains("--play"))
        QTimer::singleShot(300, &app, [&engine] {
            if (auto* c = engine.rootObjects().value(0)->findChild<EngineController*>()) c->play();
        });
    if (args.contains("--mixer-test"))
        QTimer::singleShot(1500, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!ctrl || !findItem(w->contentItem(), "fader") || !findItem(w->contentItem(), "mx-on")) { QTextStream(stderr) << "no mixer\n"; app.exit(1); return; }
            QTextStream out(stdout);
            QStringList bad;
            auto check = [&](const QString& what, bool ok, const QString& seen = {}) { out << (ok ? "ok   " : "FAIL ") << what << (seen.isEmpty() ? "" : ": " + seen) << "\n"; out.flush(); if (!ok) bad << what; };
            auto track = [&](int i) { return ctrl->mixer()["tracks"].toList().value(i).toMap(); };
            auto value = [&](const QString& id, const QString& key) { return ctrl->valuesOf(id)[key].toDouble(); };
            auto strip = [&](const QString& id) { return findItem(w->contentItem(), "mx-strip-" + id); };
            auto in = [&](QQuickItem* i, const QString& name) { return i ? findItem(i, name) : nullptr; };
            auto at = [&](QQuickItem* i, double fx = 0.5, double fy = 0.5) { return i->mapToScene(QPointF(i->width() * fx, i->height() * fy)).toPoint(); };
            auto click = [&](QQuickItem* i, Qt::KeyboardModifiers mod = {}, double fx = 0.5) { if (i) QTest::mouseClick(w, Qt::LeftButton, mod, at(i, fx)); QTest::qWait(150); };
            auto drag = [&](QPoint from, QPoint by) {
                QTest::mousePress(w, Qt::LeftButton, {}, from);
                for (int i = 1; i <= 8; ++i) { QTest::mouseMove(w, from + by * i / 8); QTest::qWait(5); }
                QTest::mouseRelease(w, Qt::LeftButton, {}, from + by);
                QTest::qWait(150);
            };
            auto wheel = [&](QQuickItem* i, int notches, Qt::KeyboardModifiers mod = {}) {
                const QPointF p = at(i);
                QWheelEvent e(p, w->mapToGlobal(p), {}, { 0, 120 * notches }, Qt::NoButton, mod, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(w, &e);
                QTest::qWait(100);
            };
            auto type = [&](const QString& s) { for (const QChar c : s) QTest::keyClick(w, c.toLatin1()); QTest::keyClick(w, Qt::Key_Return); QTest::qWait(150); };
            auto n = [](double v) { return QString::number(v, 'g', 4); };

            {   // new parts in the same strips: each shows its own level, not that of the part before
                bool right = true;
                for (int i = 0; i < 3; ++i)
                {
                    ctrl->run("phase.actions.randomizeAll('melodic')"); QTest::qWait(200);
                    for (const QVariant& t : ctrl->mixer()["tracks"].toList())
                    {
                        const QVariantMap f = t.toMap()["fader"].toMap();
                        auto* s = strip(t.toMap()["id"].toString());
                        right = right && s && std::abs(s->property("level").toDouble() - value(f["id"].toString(), f["param"].toString())) < 1e-6;
                    }
                }
                check("the strips show the levels of a new rack", right);
            }
            // a part with a level and a pan of its own
            int ti = 0;
            for (int i = 0; i < ctrl->mixer()["tracks"].toList().size(); ++i) if (track(i)["hasPan"].toBool()) { ti = i; break; }
            const QString id = track(ti)["id"].toString(), sid = "strip:" + id;
            const QVariantMap fd = track(ti)["fader"].toMap();
            const QString fid = fd["id"].toString(), fkey = fd["param"].toString();
            QQuickItem* const s0 = strip(id); // (it has to stay the same item through all of this)
            QPointer<QQuickItem> kept(s0);
            auto* fader = in(s0, "fader");
            const auto cap = [&] { return fader->mapToScene(QPointF(43, (1 - fader->property("pos").toDouble()) * (fader->height() - 16) + 8)).toPoint(); };
            QTest::mouseDClick(w, Qt::LeftButton, {}, at(fader)); QTest::qWait(150);
            check("fader: double-click is 0 dB", value(fid, fkey) == 1, n(value(fid, fkey)));
            drag(cap(), { 0, 60 });
            const double dragged = value(fid, fkey);
            check("fader: dragged down", dragged < 0.9 && dragged > 0.05, n(dragged));
            check("fader: the strip is still the same one after the drag", kept && strip(id) == s0);
            wheel(fader, 1); const double up = value(fid, fkey);
            wheel(fader, -1, Qt::ShiftModifier); const double fine = value(fid, fkey);
            check("fader: wheel, and Shift for less", up > dragged && fine < up && up - fine < (up - dragged) / 3, n(dragged) + " " + n(up) + " " + n(fine));
            click(in(s0, "mx-db")); QTest::qWait(250);
            type("-12");
            check("level typed as -12 dB", std::abs(value(fid, fkey) - 0.2512) < 0.001, n(value(fid, fkey)));
            auto* pan = in(s0, "mx-pan-" + id);
            if (track(ti)["hasPan"].toBool())
            {
                QTest::mouseClick(w, Qt::LeftButton, {}, pan->mapToScene(QPointF(49, pan->height() / 2)).toPoint()); QTest::qWait(150);
                check("pan: click at the right end", value(id, "pan") > 0.9, n(value(id, "pan")));
                QTest::mouseDClick(w, Qt::LeftButton, {}, at(pan, 0.3)); QTest::qWait(150);
                check("pan: double-click is the centre", value(id, "pan") == 0, n(value(id, "pan")));
            }
            click(in(s0, "mx-on"));
            check("off", track(ti)["off"].toBool());
            click(in(s0, "mx-on"));
            check("on again", !track(ti)["off"].toBool());

            // ---- the drawer: EQ, compressor, sends ----
            check("nothing changed yet: no mark", !in(s0, "mx-touched")->isVisible());
            click(in(s0, "mx-curve")); QTest::qWait(300);
            auto* eq = in(s0, "mx-eq");
            check("a click on the curve opens the drawer", eq && s0->width() > 300, n(s0->width()));
            if (!eq) { app.exit(1); return; }
            drag(at(in(eq, "eq-low")), { 0, -20 });
            check("EQ: low point dragged up", value(sid, "low") > 2, n(value(sid, "low")));
            drag(at(in(eq, "eq-mid")), { 25, 15 });
            check("EQ: mid point dragged down and to the right", value(sid, "mid") < -1 && value(sid, "midfreq") > 1500, n(value(sid, "mid")) + " dB at " + n(value(sid, "midfreq")));
            drag(at(in(eq, "eq-lowcut")), { 40, 0 });
            check("EQ: low cut dragged", value(sid, "lowcut") > 50, n(value(sid, "lowcut")));
            wheel(in(eq, "eq-high"), 1); wheel(in(eq, "eq-high"), 1);
            check("EQ: wheel over the high point", value(sid, "high") == 1, n(value(sid, "high")));
            click(in(s0, "mx-high")); QTest::qWait(250);
            type("-3.5");
            check("EQ: high typed", value(sid, "high") == -3.5, n(value(sid, "high")));
            QTest::mouseDClick(w, Qt::LeftButton, {}, at(in(eq, "eq-low"))); QTest::qWait(150);
            check("EQ: double-click on the low point", value(sid, "low") == 0, n(value(sid, "low")));
            for (const char* k : { "comp", "reverb", "delay" })
            {
                auto* knob = in(s0, QStringLiteral("mx-") + k);
                drag(at(knob, 0.5, 0.35), { 0, -40 });
                check(QString("knob: %1 dragged up").arg(k), value(sid, k) > 0.1, n(value(sid, k)));
            }
            check("the strip is still the same one, and marked as changed", kept && strip(id) == s0 && in(s0, "mx-touched")->isVisible());
            // the other strip opens, this one closes
            const int other = ti == 0 ? 1 : 0;
            if (auto* s1 = strip(track(other)["id"].toString()))
            {
                click(in(s1, "mx-curve")); QTest::qWait(300);
                check("only one drawer at a time", s1->width() > 300 && s0->width() < 120);
                click(in(s0, "mx-curve")); QTest::qWait(300);
            }
            click(in(s0, "mx-reset"));
            bool neutral = true;
            for (const char* k : { "low", "mid", "high", "comp", "reverb", "delay" }) neutral = neutral && value(sid, k) == 0;
            check("reset", neutral && value(sid, "lowcut") == 20 && !in(s0, "mx-touched")->isVisible());
            ctrl->act("undo", {}); QTest::qWait(150);
            check("undo brings it back, on screen too", value(sid, "comp") > 0.1 && std::abs(in(s0, "mx-comp")->property("value").toDouble() - value(sid, "comp")) < 1e-6 && in(s0, "mx-touched")->isVisible(), n(value(sid, "comp")));

            // ---- the menu of the right button, also over the fader ----
            QTest::mouseClick(w, Qt::RightButton, {}, at(fader)); QTest::qWait(150);
            if (auto* menu = findItem(w->contentItem(), "contextmenu"))
            {
                QVariantList items = menu->property("items").value<QJSValue>().toVariant().toList();
                if (items.isEmpty()) items = menu->property("items").toList();
                bool reset = false;
                for (const QVariant& i : items) reset = reset || (i.toMap()["label"].toString() == "Reset channel" && !i.toMap()["disabled"].toBool());
                check("right click: a menu with Reset channel", menu->isVisible() && reset, n(items.size()));
                QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(150);
            }

            // ---- the shared reverb: its size waits for the button to be let go ----
            if (auto* size = findItem(w->contentItem(), "mx-revsize"))
            {
                const double before = value("strip:fx", "revSize");
                const QPoint p = at(size, 0.5, 0.35);
                QTest::mousePress(w, Qt::LeftButton, {}, p);
                for (int i = 1; i <= 5; ++i) QTest::mouseMove(w, p - QPoint(0, i * 6));
                QTest::qWait(500);
                const double during = value("strip:fx", "revSize");
                QTest::mouseRelease(w, Qt::LeftButton, {}, p - QPoint(0, 30)); QTest::qWait(150);
                check("reverb size changes when the knob is let go", during == before && value("strip:fx", "revSize") > before + 0.3, n(before) + " " + n(during) + " " + n(value("strip:fx", "revSize")));
            }

            // ---- solo ----
            auto soloed = [&] { int c = 0; for (const QVariant& t : ctrl->mixer()["tracks"].toList()) c += t.toMap()["solo"].toBool(); return c; };
            auto solo = [&](int i, Qt::KeyboardModifiers mod) { const QString t = track(i)["id"].toString(); click(in(strip(t), "mx-solo-" + t), mod); };
            solo(ti, Qt::ControlModifier); solo(other, Qt::ControlModifier);
            check("solo: Ctrl+click for two", soloed() == 2, n(soloed()));
            solo(other, {}); check("solo: a click leaves only that one", soloed() == 1 && track(other)["solo"].toBool());
            solo(other, {}); check("solo: a click again clears it", soloed() == 0);

            // ---- meters ----
            auto levels = [&] { double m = 0; for (const QVariant& t : ctrl->mixer()["tracks"].toList()) if (auto* s = strip(t.toMap()["id"].toString())) if (auto* f = in(s, "fader")) { auto* l = f->property("meter").value<QObject*>(); if (l) m = std::max({ m, l->property("l").toDouble(), l->property("r").toDouble(), l->property("holdL").toDouble() }); } return m; };
            ctrl->play();
            double loud = 0;
            for (int i = 0; i < 40; ++i) { QTest::qWait(50); loud = std::max(loud, levels()); }
            check("meters move while playing", loud > 0.02, n(loud));
            ctrl->stop();
            for (int i = 0; i < 80 && levels() > 0; ++i) QTest::qWait(50);
            check("meters are at 0 after the stop", levels() == 0, n(levels()));

            // ---- a second rack: each gets a strip ----
            check("one rack: no rack strip", ctrl->mixer()["racks"].toList().isEmpty() && !strip("rack:main"));
            const QString made = ctrl->run("phase.actions.addRack(); phase.actions.rollPart('bass', 'add')"); QTest::qWait(400);
            const QVariantList racks = ctrl->mixer()["racks"].toList();
            check("two racks, two rack strips", made.isEmpty() && racks.size() == 2 && strip("rack:main") && strip(racks.value(1).toMap()["id"].toString()), made);
            if (auto* r = strip("rack:main"))
            {
                auto* panel = findItem(w->contentItem(), "mx-flick");
                panel->setProperty("contentX", panel->property("most").toDouble()); QTest::qWait(100); // the racks are at the end
                auto* rf = in(r, "fader");
                drag(rf->mapToScene(QPointF(43, (1 - rf->property("pos").toDouble()) * (rf->height() - 16) + 8)).toPoint(), { 0, 40 });
                check("rack strip: level", value("strip:rack:main", "gain") < 0.8, n(value("strip:rack:main", "gain")));
                click(in(r, "mx-on"));
                check("rack strip: off", ctrl->mixer()["racks"].toList().value(0).toMap()["off"].toBool());
            }
            {   // the song turns a knob of the mixer
                ctrl->run("phase.actions.randomizeAll('melodic'); phase.song.autoArrangeSong()"); QTest::qWait(500);
                const auto lanes = [&] { return ctrl->arrange()["automation"].toList(); };
                const auto laneOf = [&](const QString& module) { for (const QVariant& l : lanes()) if (l.toMap()["module"] == module) return l.toMap(); return QVariantMap {}; };
                const QString tid = track(0)["id"].toString(), sid2 = "strip:" + tid;
                auto* flick = findItem(w->contentItem(), "mx-flick"); flick->setProperty("contentX", 0);
                if (!in(strip(tid), "mx-reverb")) click(in(strip(tid), "mx-curve"));
                QTest::qWait(500);
                const double own = value(sid2, "reverb"); // (the part may have had one before)
                auto* knob = in(strip(tid), "mx-reverb");
                check("automation: the drawer is open", knob != nullptr);
                if (knob) {
                    QTest::mouseClick(w, Qt::RightButton, {}, at(knob, 0.5, 0.35)); QTest::qWait(250);
                    auto* menuItem = findItem(w->contentItem(), "menu-Automate");
                    check("automation: the knob's menu", menuItem && menuItem->isVisible());
                    if (menuItem && menuItem->isVisible()) click(menuItem);
                    QTest::qWait(300);
                    const QString lane = laneOf(sid2)["id"].toString();
                    check("automation: a lane for the reverb send", laneOf(sid2)["param"].toString() == "reverb", QString::number(lanes().size()));
                    ctrl->run("phase.song.setAutomationPoints('" + lane + "', [{ bar: 0, v: 0.8 }])");
                    click(findItem(w->contentItem(), "view-mixer")); QTest::qWait(300);
                    auto* s = strip(tid);
                    check("automation: at rest the knob shows its own value", s && s->property("reverb").toDouble() == own, s ? n(s->property("reverb").toDouble()) : "");
                    ctrl->play(); QTest::qWait(1500);
                    s = strip(tid);
                    check("automation: it moves with the song", s && std::abs(s->property("reverb").toDouble() - 0.8) < 1e-6, s ? n(s->property("reverb").toDouble()) : "");
                    check("automation: its own value stays", value(sid2, "reverb") == own);
                    {   // ... and one of the master
                        ctrl->stop(); QTest::qWait(200);
                        auto* mk = findItem(w->contentItem(), "master-lowcut");
                        const double stands = ctrl->master()["lowcut"].toDouble();
                        QTest::mouseClick(w, Qt::RightButton, {}, at(mk, 0.5, 0.35)); QTest::qWait(250);
                        auto* go = findItem(w->contentItem(), "menu-Automate");
                        check("automation: the master's menu", go && go->isVisible());
                        if (go && go->isVisible()) click(go);
                        QTest::qWait(300);
                        const QString mid = laneOf("strip:master")["id"].toString();
                        ctrl->run("phase.song.setAutomationPoints('" + mid + "', [{ bar: 0, v: 200 }])");
                        click(findItem(w->contentItem(), "view-mixer")); QTest::qWait(300);
                        ctrl->play(); QTest::qWait(1200);
                        mk = findItem(w->contentItem(), "master-lowcut");
                        check("automation: the master's knob moves", std::abs(mk->property("value").toDouble() - 200) < 1e-6 && ctrl->master()["lowcut"].toDouble() == stands, n(mk->property("value").toDouble()));
                        s = strip(tid);
                    }
                    ctrl->stop(); QTest::qWait(400);
                    check("automation: the master's knob is back", findItem(w->contentItem(), "master-lowcut")->property("value").toDouble() == ctrl->master()["lowcut"].toDouble());
                    check("automation: and back when it stops", s && s->property("reverb").toDouble() == own, s ? n(s->property("reverb").toDouble()) : "");
                }
            }
            click(findItem(w->contentItem(), "view-racks")); QTest::qWait(400);
            ctrl->act("showRack", { "main" }); QTest::qWait(200);
            if (auto* area = findItem(w->contentItem(), "tab-area")) {
                const QPoint name = area->mapToScene(QPointF(24, 14)).toPoint();
                QTest::mouseDClick(w, Qt::LeftButton, {}, name); QTest::qWait(150);
                check("rack tab: double-click types the name", findItem(w->contentItem(), "rack-name") != nullptr);
                type("Drums");
                check("rack tab: renamed, the mixer too", ctrl->racks().value(0).toMap()["name"].toString() == "Drums" && ctrl->mixer()["racks"].toList().value(0).toMap()["label"].toString() == "Drums", ctrl->racks().value(0).toMap()["name"].toString());
            }
            auto* tl = findItem(w->contentItem(), "tab-level");
            check("rack tab: a level with two racks", tl && tl->isVisible());
            if (tl) {
                const auto gain = [&] { return value("strip:rack:main", "gain"); };
                QTest::mouseDClick(w, Qt::LeftButton, {}, at(tl)); QTest::qWait(150);
                check("rack tab: double-click is 0 dB", gain() == 1, n(gain()));
                drag(at(tl), { 0, 24 });
                check("rack tab: dragged down", gain() < 0.9 && gain() > 0.1, n(gain()));
                const double low = gain();
                wheel(tl, 1);
                check("rack tab: wheel", gain() > low, n(gain()));
                ctrl->setParam("strip:rack:main", "gain", 0.5); QTest::qWait(50);
                check("rack tab: follows the mixer", std::abs(tl->property("gain").toDouble() - 0.5) < 1e-6);
            }
            out << (bad.isEmpty() ? "mixer: all ok" : "mixer: FAILED " + bad.join(", ")) << "\n";
            app.exit(bad.isEmpty() ? 0 : 1);
        });
    for (const QString& arg : args) if (arg.startsWith("--mixer-shots="))   // pictures of the Mixer while it plays: as it is, with a drawer out, with two racks (with --panels=mixer and a rack from --run)
        QTimer::singleShot(1500, &app, [&engine, &app, file = arg.mid(14)] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!ctrl) { app.exit(1); return; }
            QStringList ids;
            for (const QVariant& t : ctrl->mixer()["tracks"].toList()) if (t.toMap()["type"].toString() != "rest") ids << t.toMap()["id"].toString();
            const auto put = [&](int i, const char* k, double v) { if (i < ids.size()) ctrl->setParam("strip:" + ids[i], k, v); };
            ctrl->play();
            QTest::qWait(1500);
            w->grabWindow().save(file + "-plain.png");
            put(1, "low", 4); put(1, "mid", -5); put(1, "midfreq", 700); put(1, "high", 3); put(1, "lowcut", 60); put(1, "comp", 0.45); put(1, "reverb", 0.3);
            put(2, "lowcut", 180); put(2, "high", 5); put(2, "delay", 0.4); put(3, "mid", 4); put(3, "midfreq", 2500);
            if (ids.size() > 1) if (auto* s = findItem(w->contentItem(), "mx-strip-" + ids[1])) if (auto* c = findItem(s, "mx-curve")) QTest::mouseClick(w, Qt::LeftButton, {}, c->mapToScene(QPointF(c->width() / 2, c->height() / 2)).toPoint());
            QTest::mouseMove(w, { 5, w->height() - 5 });
            QTest::qWait(1200);
            w->grabWindow().save(file + "-open.png");
            ctrl->run("phase.actions.addRack(); phase.actions.rollPart('bass', 'add'); phase.actions.rollPart('pad', 'add')");
            QTest::qWait(1800);
            if (auto* f = findItem(w->contentItem(), "mx-flick")) f->setProperty("contentX", f->property("most"));
            QTest::qWait(100);
            w->grabWindow().save(file + "-racks.png");
            app.exit(0);
        });
    for (const QString& arg : args) if (arg.startsWith("--arrange-shots="))   // pictures of the Arrange view in different states, and how long its frames take (with --panels=arrange and a song from --run)
        QTimer::singleShot(1500, &app, [&engine, &app, dir = arg.mid(16)] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* panel = w ? findItem(w->contentItem(), "arrange") : nullptr;
            auto* view = w ? findItem(w->contentItem(), "arrange-view") : nullptr;
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!panel || !view || !ctrl) { app.exit(1); return; }
            auto prop = [&](const char* n) { return panel->property(n).toDouble(); };
            auto pt = [&](double bar, int lane, double f) { return panel->mapToScene(QPointF(prop("labelW") + bar * prop("px") - view->property("contentX").toDouble(), prop("laneTop") + lane * (prop("laneH") + 2) + prop("laneH") * f - view->property("contentY").toDouble())).toPoint(); };
            auto shot = [&](const char* name) { const int full = w->width(); w->resize(full + 2, w->height()); QTest::qWait(80); w->resize(full, w->height()); QTest::qWait(250); w->grabWindow().save(dir + "/" + name + ".png"); };
            auto frames = [&](const char* what, auto step) {
                double sum = 0, worst = 0;
                for (int i = 0; i < 90; ++i) { step(i); QElapsedTimer t; t.start(); QCoreApplication::processEvents(); w->grabWindow(); const double ms = t.nsecsElapsed() / 1e6; sum += ms; worst = std::max(worst, ms); }
                QTextStream(stdout) << what << ": " << QString::number(sum / 90, 'f', 1) << " ms a frame, longest " << QString::number(worst, 'f', 1) << "\n";
            };
            panel->forceActiveFocus();
            shot("start");
            QTest::mouseMove(w, pt(12, 0, 0.5)); shot("hover");
            QTest::keyClick(w, Qt::Key_F); shot("fit");
            frames("standing still", [](int) {});
            frames("scrolling", [&](int i) { view->setProperty("contentX", i * 37.0); });
            panel->setProperty("px", 6); view->setProperty("contentX", 0);
            frames("scrolling, zoomed out", [&](int i) { view->setProperty("contentX", i * 9.0); });
            view->setProperty("contentX", 0);
            frames("zooming", [&](int i) { panel->setProperty("px", 5 + i * 0.6); });
            panel->setProperty("laneSize", "S"); panel->setProperty("px", 64); view->setProperty("contentX", 64 * 7); shot("in-small");
            panel->setProperty("laneSize", "L"); panel->setProperty("px", 30); view->setProperty("contentX", 0); shot("large");
            QTest::mouseClick(w, Qt::RightButton, {}, pt(12, 0, 0.5)); shot("menu-clip"); QTest::keyClick(w, Qt::Key_Escape);
            {   // a part on its way to another place
                auto head = [&](int i) { return panel->mapToScene(QPointF(60, prop("laneTop") + (i + 0.26) * (prop("laneH") + prop("laneGap")))).toPoint(); };
                if (auto* m = findItem(w->contentItem(), "contextmenu")) QMetaObject::invokeMethod(m, "close");
                panel->setProperty("laneSize", "M"); QTest::qWait(150);
                QTest::mousePress(w, Qt::LeftButton, {}, head(3));
                for (int i = 1; i <= 8; ++i) QTest::mouseMove(w, head(3) + (head(1) - head(3)) * i / 8 + QPoint(4, 12));
                QTest::qWait(300); w->grabWindow().save(dir + "/moving.png");
                QTest::mouseRelease(w, Qt::LeftButton, {}, head(1)); QTest::qWait(150);
                panel->setProperty("laneSize", "L");
            }
            {   // clips with colours of their own, and the menu that gives them
                if (auto* m = findItem(w->contentItem(), "contextmenu")) QMetaObject::invokeMethod(m, "close");   // (a window without the keyboard gets no Escape)
                ctrl->run("(function(){var l=JSON.parse(phase.snapshotJson()).arrange.lanes,c=['#ff6b6b','#ff9f45','#ffd166','#6fcf7c','#4db6e8','#b388ff'],n=0;Object.keys(l).forEach(function(t,i){l[t].forEach(function(x,k){if((i+k)%3==0)phase.song.setClipsColor([{track:t,start:x.start}],c[n++%6])})})})()");
                const double was = prop("px"); panel->setProperty("laneSize", "M"); panel->setProperty("px", 16);
                QTest::qWait(200);
                shot("colours");
                QTest::mouseClick(w, Qt::RightButton, {}, pt(12, 0, 0.5)); QTest::qWait(100);
                if (auto* m = findItem(w->contentItem(), "contextmenu"); m && m->isVisible())
                    if (auto* row = findItem(m, QString::fromUtf8("menu-Colour\u2026"))) QTest::mouseClick(w, Qt::LeftButton, {}, row->mapToScene(QPointF(40, 12)).toPoint());
                shot("menu-colours");
                if (auto* m = findItem(w->contentItem(), "contextmenu")) QMetaObject::invokeMethod(m, "close");
                panel->setProperty("laneSize", "L"); panel->setProperty("px", was);
            }
            QTest::mouseClick(w, Qt::RightButton, {}, panel->mapToScene(QPointF(prop("labelW") + 20, prop("laneTop") - 14)).toPoint()); shot("menu-section"); QTest::keyClick(w, Qt::Key_Escape);
            panel->setProperty("laneSize", "S"); QTest::keyClick(w, Qt::Key_F);
            view->setProperty("contentY", 1e6 > view->property("contentHeight").toDouble() ? std::max(0.0, view->property("contentHeight").toDouble() - view->height()) : 0.0); shot("automation");
            view->setProperty("contentY", 0);
            if (auto* add = findItem(w->contentItem(), "auto-add")) { QTest::mouseClick(w, Qt::LeftButton, {}, add->mapToScene(QPointF(10, 10)).toPoint()); shot("picker"); }
            app.exit(0);
        });
    if (args.contains("--update-test"))   // a made-up new version: the button, the dialog, the settings; nothing is asked or downloaded. --shot-update=X saves X-bar.png, X-dialog.png, X-settings.png
        QTimer::singleShot(1200, &app, [&engine, &app, args] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* up = w ? w->findChild<Updater*>() : nullptr;
            QTextStream out(stdout);
            QStringList bad;
            auto check = [&](const QString& what, bool ok) { out << (ok ? "ok   " : "FAIL ") << what << "\n"; if (!ok) bad << what; };
            QString shots;
            for (const QString& a : args) if (a.startsWith("--shot-update=")) shots = a.mid(14);
            auto shot = [&](const char* name) { if (!shots.isEmpty()) { QTest::qWait(250); w->grabWindow().save(shots + name); } };
            auto* button = w ? findItem(w->contentItem(), "update-button") : nullptr;
            auto* dialog = w ? findItem(w->contentItem(), "update") : nullptr;
            auto* settings = w ? findItem(w->contentItem(), "settings") : nullptr;
            if (!up || !button || !dialog || !settings) { QTextStream(stderr) << "no updater\n"; app.exit(1); return; }
            QTest::qWait(3000);
            check("a test never asks for updates", up->state() == "idle");
            check("no button without a new version", !button->isVisible());
            Updater::Release r;
            r.version = "9.9.9"; r.hasAsset = true;
            r.notes = Updater::plainNotes("**New**\n- PHASE looks for new versions by itself\n- An update takes one click\n\n**Fixed**\n- Some icons were missing parts");
            up->show(r);
            QTest::qWait(100);
            check("the button is there", button->isVisible() && up->latest() == "9.9.9");
            const QRectF b = button->mapRectToScene(button->boundingRect());
            check("the button is inside the window", b.left() > 0 && b.right() < w->width());
            shot("-bar.png");
            QTest::mouseClick(w, Qt::LeftButton, {}, b.center().toPoint());
            QTest::qWait(100);
            check("a click opens the dialog", dialog->isVisible());
            auto* go = findItem(dialog, "update-go");
            check("an own build only gets the download page", !up->canInstall() && go && go->property("text").toString() == "Open the download page");
            shot("-dialog.png");
            QMetaObject::invokeMethod(dialog, "close");
            QMetaObject::invokeMethod(settings, "open");
            if (auto* f = settings->findChild<QQuickItem*>("settings-page")) f->setProperty("contentY", f->property("contentHeight").toDouble() - f->height());
            shot("-settings.png");
            QMetaObject::invokeMethod(settings, "close");
            out << "update: " << (bad.isEmpty() ? QString("all ok") : "FAILED " + bad.join(", ")) << "\n";
            out.flush();
            app.exit(bad.isEmpty() ? 0 : 1);
        });
    if (args.contains("--hands-test"))   // the hand and the song on the same knob, double-clicks that slip, keys that must not reach a view nobody sees
        QTimer::singleShot(1500, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!ctrl) { app.exit(1); return; }
            bool ok = true;
            const auto check = [&](const char* what, bool good, const QString& got = {}) { ok = ok && good; QTextStream(stdout) << (good ? "ok   " : "FAIL ") << what << (got.isEmpty() ? "" : ": " + got) << "\n"; };
            const auto find = [&](const char* name) { return findItem(w->contentItem(), name); };
            const auto value = [&](const QString& id, const QString& key) { return ctrl->valuesOf(id)[key].toDouble(); };
            const auto num = [](double v) { return QString::number(v, 'g', 4); };
            const auto at = [](QQuickItem* i, double fx = 0.5, double fy = 0.5) { return i->mapToScene(QPointF(i->width() * fx, i->height() * fy)).toPoint(); };
            const auto js = [&](const QString& e) { return ctrl->eval(e); };
            const auto show = [&](const char* view, bool add = false) { QMetaObject::invokeMethod(w, "showPanel", Q_ARG(QVariant, QString(view)), Q_ARG(QVariant, add)); QTest::qWait(300); };
            const auto near = [](double a, double b) { return std::abs(a - b) < 1e-3; };
            const auto slip = [&](QPoint p, QPoint by) { // a double-click that moves before it is let go
                QTest::qWait(500);
                QTest::mouseClick(w, Qt::LeftButton, {}, p);
                QTest::mousePress(w, Qt::LeftButton, {}, p);
                QMouseEvent twice(QEvent::MouseButtonDblClick, QPointF(p), w->mapToGlobal(QPointF(p)), Qt::LeftButton, Qt::LeftButton, {}); // (QTest only makes one that is let go on the spot)
                QCoreApplication::sendEvent(w, &twice); QTest::qWait(5);
                QTest::mouseMove(w, p + by); QTest::qWait(5);
                QTest::mouseRelease(w, Qt::LeftButton, {}, p + by); QTest::qWait(300);
            };
            const auto count = [&] { return ctrl->layout().size(); };
            ctrl->run("phase.actions.randomizeAll('melodic'); phase.song.autoArrangeSong()"); QTest::qWait(500);
            show("mixer");
            QVariantMap t;
            for (const QVariant& x : ctrl->mixer()["tracks"].toList()) if (x.toMap()["hasPan"].toBool()) { t = x.toMap(); break; }
            const QString id = t["id"].toString(), sid = "strip:" + id, fid = t["fader"].toMap()["id"].toString(), fk = t["fader"].toMap()["param"].toString();
            auto* s = find(("mx-strip-" + id).toUtf8().constData());
            if (!s) { app.exit(1); return; }
            QTest::mouseClick(w, Qt::LeftButton, {}, at(findItem(s, "mx-curve"))); QTest::qWait(500);

            auto* fader = findItem(s, "fader");
            ctrl->setParam(fid, fk, 0.3); QTest::qWait(100);
            slip(fader->mapToScene(QPointF(43, (1 - fader->property("pos").toDouble()) * (fader->height() - 16) + 8)).toPoint(), { 0, 2 });
            check("a double-click that slips: fader", value(fid, fk) == 1, num(value(fid, fk)));
            ctrl->setParam(sid, "low", 8.0); slip(at(findItem(s, "mx-low")), { 0, 2 });
            check("... number", value(sid, "low") == 0, num(value(sid, "low")));
            ctrl->setParam(sid, "reverb", 0.6); slip(at(findItem(s, "mx-reverb"), 0.5, 0.35), { 0, 2 });
            check("... knob", value(sid, "reverb") == 0, num(value(sid, "reverb")));
            ctrl->run("phase.actions.setMaster({ drive: 0.7 })"); slip(at(find("master-drive"), 0.5, 0.35), { 0, 2 });
            check("... master knob", near(ctrl->master()["drive"].toDouble(), 0.1), num(ctrl->master()["drive"].toDouble()));

            // ---- lanes that come and go, and the hand on an automated knob ----
            const auto lane = [&](const QString& m, const char* p, double v) { ctrl->run(QString("(function(){const i=phase.song.addAutomation('%1','%2');phase.song.setAutomationPoints(i,[{bar:0,v:%3}])})()").arg(m, p).arg(v)); };
            const auto laneId = [&](const QString& m, const char* p) { return js(QString("phase.song.automationLaneFor('%1','%2')").arg(m, p)).toString(); };
            ctrl->setParam(sid, "reverb", 0.1); ctrl->setParam(sid, "delay", 0.1);
            lane(sid, "reverb", 0.8); lane(sid, "delay", 0.7); lane("strip:master", "drive", 0.9); lane("strip:master", "glue", 0.8);
            QTest::qWait(200); ctrl->play(); QTest::qWait(1500);
            check("the song turns the knobs", near(s->property("reverb").toDouble(), 0.8) && near(find("master-drive")->property("value").toDouble(), 0.9));
            ctrl->run("phase.song.removeAutomation('" + laneId(sid, "reverb") + "');phase.song.removeAutomation('" + laneId("strip:master", "drive") + "')"); QTest::qWait(300);
            check("a lane is taken away: the knob shows its own value", near(s->property("reverb").toDouble(), 0.1) && near(find("master-drive")->property("value").toDouble(), 0.1), num(s->property("reverb").toDouble()));
            auto* knob = findItem(s, "mx-delay");
            const QPoint k = at(knob, 0.5, 0.35);
            QTest::mousePress(w, Qt::LeftButton, {}, k); QTest::qWait(300);
            check("in the hand it shows what is heard", near(s->property("delay").toDouble(), 0.1) && js("phase.store.get().heldLanes.size").toInt() == 1, num(s->property("delay").toDouble()));
            QTest::mouseMove(w, k - QPoint(0, 4)); QTest::qWait(50);
            check("... and is turned from there", value(sid, "delay") > 0.1 && value(sid, "delay") < 0.2, num(value(sid, "delay")));
            QTest::mouseRelease(w, Qt::LeftButton, {}, k - QPoint(0, 4)); QTest::qWait(400);
            check("let go, the song has it again", near(s->property("delay").toDouble(), 0.7) && js("phase.store.get().heldLanes.size").toInt() == 0);
            QTest::mousePress(w, Qt::LeftButton, {}, k); QTest::qWait(200);
            ctrl->run("phase.actions.randomizeAll('melodic')"); QTest::qWait(400);
            QTest::mouseRelease(w, Qt::LeftButton, {}, k); QTest::qWait(200);
            ctrl->act("undo", {}); QTest::qWait(300);
            check("a knob that goes while it is held holds nothing", js("phase.store.get().heldLanes.size").toInt() == 0, js("phase.store.get().heldLanes.size").toString());
            ctrl->run("phase.song.setAutomationPoints('" + laneId(sid, "delay") + "', [])"); QTest::qWait(300);
            s = find(("mx-strip-" + id).toUtf8().constData());
            check("a lane without points turns nothing", s && near(s->property("delay").toDouble(), value(sid, "delay")));

            // ---- the level in Arrange ----
            const QString t0 = ctrl->arrange()["tracks"].toList().value(0).toMap()["id"].toString();
            const QVariantMap f0 = ctrl->arrange()["tracks"].toList().value(0).toMap()["fader"].toMap();
            const QString hid = f0["id"].toString(), hk = f0["param"].toString();
            ctrl->setParam(hid, hk, 0.9); lane(hid, hk.toUtf8().constData(), 0.2);
            show("arrange"); QTest::qWait(600);
            auto* head = find("track-head");
            check("Arrange shows the level the song sets", head && near(head->property("level").toDouble(), 0.2), head ? num(head->property("level").toDouble()) : "");
            QTest::mousePress(w, Qt::LeftButton, {}, at(find("head-level"))); QTest::qWait(200);
            check("... and its own in the hand", near(head->property("level").toDouble(), 0.9) && js("phase.store.get().heldLanes.size").toInt() == 1);
            show("mixer"); QTest::mouseRelease(w, Qt::LeftButton, {}, { 5, w->height() / 2 }); show("arrange");
            head = find("track-head");
            check("the view changed under the hand: let go all the same", !head->property("turning").toBool() && js("phase.store.get().heldLanes.size").toInt() == 0);
            ctrl->stop(); QTest::qWait(300);
            ctrl->run("phase.song.removeAutomation('" + laneId(hid, hk.toUtf8().constData()) + "')"); QTest::qWait(200);
            ctrl->setParam(hid, hk, 0.3); slip(at(find("head-level"), 0.35), { 2, 0 });
            check("a double-click that slips: the level in Arrange", near(value(hid, hk), f0["def"].toDouble()), num(value(hid, hk)));

            // ---- a lane that is made anew under a drag ----
            auto* panel = find("arrange");
            panel->setProperty("autoDraft", QVariantMap { { "x", QVariantList {} } });
            ctrl->run("phase.song.addAutomation('strip:fx', 'dlyTone')"); QTest::qWait(200);
            check("a drag that lost its lane leaves nothing behind", panel->property("autoDraft").toMap().isEmpty() && panel->property("autoDraft").value<QJSValue>().toVariant().toMap().isEmpty());

            // ---- keys ----
            const int all = count();
            const auto wipe = [&] { QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier); QTest::keyClick(w, Qt::Key_C); QTest::keyClick(w, Qt::Key_Escape); QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier); QTest::keyClick(w, Qt::Key_Delete); QTest::qWait(300); };
            show("racks"); QTest::mouseClick(w, Qt::LeftButton, {}, { w->width() - 40, w->height() / 2 }); QTest::qWait(300);
            show("mixer"); wipe();
            check("in the Mixer no key reaches the rack behind it", count() == all, QString::number(count()));
            s = find(("mx-strip-" + id).toUtf8().constData());
            QTest::mouseClick(w, Qt::LeftButton, {}, at(findItem(s, "mx-db"))); QTest::qWait(400);
            check("(a number is being typed)", find("mx-type") != nullptr);
            QTest::mouseClick(w, Qt::LeftButton, {}, at(find("mixer-title") ? find("mixer-title") : s, 0.5, 0.02)); QTest::qWait(300); wipe();
            check("... nor after typing a number", count() == all && ctrl->notes().isEmpty(), QString::number(count()));
            show("racks"); show("arrange");
            const auto clips = [&] { return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(ctrl->arrange()["lanes"].toMap())).toJson()); };
            QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier); QTest::qWait(100);
            const QString before = clips();
            QTest::keyClick(w, Qt::Key_Delete); QTest::qWait(300);
            check("in Arrange the keys are for its clips", count() == all && clips() != before, QString::number(count()));
            ctrl->act("undo", {}); QTest::qWait(300);
            const QString whole = clips();
            const QString section = ctrl->arrange()["markers"].toList().value(0).toMap()["id"].toString();
            QMetaObject::invokeMethod(panel, "selectAll"); panel->setProperty("renaming", section); QTest::qWait(200);
            check("(a section is being named)", find("section-name") != nullptr);
            for (int i = 0; i < 3; ++i) QTest::keyClick(w, Qt::Key_Right);
            QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier); QTest::qWait(200);
            check("while a section is named the arrows move no clips", clips() == whole);
            QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(100);

            // ---- room for the views ----
            w->resize(1200, 800); QTest::qWait(300);
            show("racks"); show("mixer", true); show("arrange", true);
            check("what does not fit is not squeezed in", find("arrange")->isVisible() && find("arrange")->height() > 150 && (!find("mx-flick")->isVisible() || find("mx-flick")->height() > 200), num(find("arrange")->height()));
            QTextStream(stdout) << (ok ? "hands: all ok\n" : "hands: FAILED\n");
            app.exit(ok ? 0 : 1);
        });
    if (args.contains("--arrange-test"))
        QTimer::singleShot(1500, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* panel = w ? findItem(w->contentItem(), "arrange") : nullptr;
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!panel || !ctrl) { QTextStream(stderr) << "no arrange panel\n"; app.exit(1); return; }
            const double px = panel->property("px").toDouble(), labelW = panel->property("labelW").toDouble();
            const double top = panel->property("laneTop").toDouble(), laneH = panel->property("laneH").toDouble(), gap = panel->property("laneGap").toDouble();
            auto laneY = [&](int i) { return top + i * (laneH + gap) + laneH / 2; };
            auto at = [&](double bar, double y) { return panel->mapToScene(QPointF(labelW + bar * px, y)).toPoint(); };
            auto lanes = [&]() { return ctrl->arrange()["lanes"].toMap(); };
            auto firstTrack = [&]() { return ctrl->arrange()["tracks"].toList().value(0).toMap()["id"].toString(); };
            auto clipsOf = [&](const QString& t) { return lanes()[t].toList(); };
            const QString t0 = firstTrack();
            const QVariantMap c0 = clipsOf(t0).value(0).toMap();
            const int s0 = c0["start"].toInt(), l0 = c0["len"].toInt();
            // a knob drawn over that clip goes along with it
            auto highPoint = [&]() -> double {
                for (const QVariant& l : ctrl->arrange()["automation"].toList())
                    if (l.toMap()["module"].toString() == t0)
                        for (const QVariant& q : l.toMap()["points"].toList())
                            if (std::abs(q.toMap()["v"].toDouble() - 0.8125) < 1e-6) return q.toMap()["bar"].toDouble();
                return -1;
            };
            ctrl->run(QString("(function(){const id=phase.song.addAutomation('%1','density');phase.song.setAutomationPoints(id,[{bar:%2,v:0.25},{bar:%3,v:0.8125}])})()").arg(t0).arg(s0).arg(s0 + 0.5));
            QTest::qWait(100);
            const double high0 = highPoint();
            QTextStream(stdout) << "first clip of " << t0.left(6) << ": bar " << s0 << " len " << l0 << ", clips in lane " << clipsOf(t0).size() << "\n";
            // move it three bars to the right (the lane's next clip is far away in an auto arrangement)
            const double grabBar = s0 + std::min(l0 - 1, 2) + 0.5;
            QTest::mousePress(w, Qt::LeftButton, {}, at(grabBar, laneY(0)));
            for (int i = 1; i <= 6; ++i) QTest::mouseMove(w, at(grabBar + i * 0.5, laneY(0)));
            QTest::mouseRelease(w, Qt::LeftButton, {}, at(grabBar + 3, laneY(0)));
            QTest::qWait(150);
            QTextStream(stdout) << "after dragging 3 bars right: first clip starts at bar " << clipsOf(t0).value(0).toMap()["start"].toInt() << " (was " << s0 << ")\n";
            const double high1 = highPoint();
            ctrl->run("phase.actions.undo()");
            QTest::qWait(100);
            QTextStream(stdout) << "after undo: " << clipsOf(t0).value(0).toMap()["start"].toInt() << "\n";
            QTextStream(stdout) << "automation point of the clip: bar " << high0 << " -> " << high1 << ", after undo " << highPoint() << "\n";
            // select the clip and delete it with the Delete key
            const int n0 = clipsOf(t0).size();
            QTest::mouseClick(w, Qt::LeftButton, {}, at(s0 + 0.5 + std::min(l0 - 1, 1), laneY(0)));
            QTest::keyClick(w, Qt::Key_Delete);
            QTest::qWait(150);
            QTextStream(stdout) << "Delete key: clips in the lane " << n0 << " -> " << clipsOf(t0).size() << "\n";
            ctrl->run("phase.actions.undo()");
            QTest::qWait(100);
            // drag on the ruler to loop bars 2..5
            const double ry = top - panel->property("headH").toDouble() + 9;
            QTest::mousePress(w, Qt::LeftButton, {}, at(2.5, ry));
            for (int i = 1; i <= 6; ++i) QTest::mouseMove(w, at(2.5 + i * 0.5, ry));
            QTest::mouseRelease(w, Qt::LeftButton, {}, at(5.5, ry));
            QTest::qWait(150);
            const QVariantMap loop = ctrl->arrange()["loop"].toMap();
            QTextStream(stdout) << "ruler drag 2..5: loop start " << loop["start"].toInt() << " len " << loop["len"].toInt() << "\n";
            // draw tool: B, then drag on an empty stretch of lane 0
            QTest::keyClick(w, Qt::Key_B);
            const int n1 = clipsOf(t0).size();
            double gapBar = 0;
            const QVariantList cl = clipsOf(t0);
            int end = 0; for (const QVariant& cv : cl) end = std::max(end, cv.toMap()["start"].toInt() + cv.toMap()["len"].toInt());
            gapBar = end + 2;
            QTest::mousePress(w, Qt::LeftButton, {}, at(gapBar + 0.5, laneY(0)));
            for (int i = 1; i <= 4; ++i) QTest::mouseMove(w, at(gapBar + 0.5 + i * 0.5, laneY(0)));
            QTest::mouseRelease(w, Qt::LeftButton, {}, at(gapBar + 2.5, laneY(0)));
            QTest::qWait(150);
            QTextStream(stdout) << "draw tool at the end of lane 0: clips " << n1 << " -> " << clipsOf(t0).size() << (clipsOf(t0).size() == n1 + 1 ? " (one more)" : " (WRONG)") << "\n";
            {   // S splits the selected clip at the mouse position when stopped (at the playhead while playing)
                QTest::keyClick(w, Qt::Key_V);
                if (l0 >= 2) {
                    QTest::mouseClick(w, Qt::LeftButton, {}, at(s0 + 0.5, laneY(0)));
                    QTest::mouseMove(w, at(s0 + 1.5, laneY(0)));
                    QTest::qWait(100);
                    const int ns0 = clipsOf(t0).size();
                    QTest::keyClick(w, Qt::Key_S);
                    QTest::qWait(150);
                    QTextStream(stdout) << "S splits the selected clip: clips " << ns0 << " -> " << clipsOf(t0).size() << "\n";
                } else QTextStream(stdout) << "S split: skipped (first clip is 1 bar)\n";
            }
            // ---- on a song built here: four lanes, eight bars of clips each ----
            bool ok = true;
            auto check = [&](bool cond, const QString& what) { QTextStream(stdout) << (cond ? "  ok   " : "  FAIL ") << what << "\n"; if (!cond) ok = false; };
            auto clip = [](const QVariant& v) { const QVariantMap m = v.toMap(); return QString("%1+%2 in%3 out%4 glide%5").arg(m["start"].toInt()).arg(m["len"].toInt()).arg(m["fadeIn"].toInt()).arg(m["fadeOut"].toInt()).arg(m["glide"].toInt()); };
            auto text = [&](const QString& t) { QStringList l; for (const QVariant& c : clipsOf(t)) l << clip(c); return l.join(" | "); };
            auto prop = [&](const char* n) { return panel->property(n).toDouble(); };
            auto view = [&] { return findItem(w->contentItem(), "arrange-view"); };
            auto pt = [&](double bar, double y) { return panel->mapToScene(QPointF(prop("labelW") + bar * prop("px") - view()->property("contentX").toDouble(), y)).toPoint(); };
            auto rowY = [&](int i, double f) { return prop("laneTop") + i * (prop("laneH") + prop("laneGap")) + prop("laneH") * f - view()->property("contentY").toDouble(); };
            auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}) {
                QTest::mouseMove(w, a); QTest::mousePress(w, Qt::LeftButton, mods, a);
                for (int i = 1; i <= 8; ++i) QTest::mouseMove(w, a + (b - a) * i / 8);
                QTest::mouseRelease(w, Qt::LeftButton, mods, b); QTest::qWait(120);
            };
            auto undo = [&] { ctrl->run("phase.actions.undo()"); QTest::qWait(80); };
            ctrl->run("phase.actions.newPatch();['drums','bass','bass','pad'].forEach(function(t,i){phase.actions.addModule(t,100+i*300,100)});"
                      "var ids=phase.store.get().patch.modules.filter(function(m){return ['drums','bass','pad'].indexOf(m.type)>=0}).map(function(m){return m.id});"
                      "var l={};ids.forEach(function(id){l[id]=[{start:0,len:8},{start:8,len:8}]});phase.song.commitLanes(l);phase.song.setSongEnabled(true)");
            QTest::qWait(200);
            QStringList ids;
            for (const QVariant& t : ctrl->arrange()["tracks"].toList()) ids << t.toMap()["id"].toString();
            check(ids.size() == 4, "a rack with four parts");
            if (ids.size() != 4) { app.exit(1); return; }
            QTest::keyClick(w, Qt::Key_V);
            // the corners fade, in whole bars
            drag(pt(8, rowY(1, 0)) + QPoint(7, 8), pt(11, rowY(1, 0)) + QPoint(0, 8));
            check(text(ids[1]) == "0+8 in0 out0 glide0 | 8+8 in3 out0 glide0", "the left corner drags a fade in: " + text(ids[1]));
            drag(pt(16, rowY(1, 0)) + QPoint(-8, 8), pt(14, rowY(1, 0)) + QPoint(0, 8));
            check(text(ids[1]).endsWith("8+8 in3 out2 glide0"), "the right one a fade out: " + text(ids[1]));
            undo(); undo();
            check(text(ids[1]).endsWith("8+8 in0 out0 glide0"), "each is one undo step");
            // a colour of its own, from the menu; the pieces of a split clip keep it, its neighbour has none
            {
                auto colors = [&](const QString& t) { QStringList l; for (const QVariant& c : clipsOf(t)) l << c.toMap().value("color", "-").toString(); return l.join(" "); };
                auto pick = [&](const char* item) {
                    auto* menu = findItem(w->contentItem(), "contextmenu");
                    auto* row = menu && menu->isVisible() ? findItem(menu, QString::fromUtf8(item)) : nullptr;
                    if (row) QTest::mouseClick(w, Qt::LeftButton, {}, row->mapToScene(QPointF(40, 12)).toPoint());
                    QTest::qWait(120);
                    return row != nullptr;
                };
                QTest::keyClick(w, Qt::Key_Escape);
                QTest::mouseClick(w, Qt::RightButton, {}, pt(12, rowY(1, 0.6))); QTest::qWait(120);
                auto* menu = findItem(w->contentItem(), "contextmenu");
                const bool opened = menu && menu->isVisible();
                QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(60);
                check(opened && !menu->isVisible(), "Escape closes the menu");
                QTest::mouseClick(w, Qt::RightButton, {}, pt(12, rowY(1, 0.6))); QTest::qWait(120);
                const bool found = pick("menu-Colour\u2026") && pick("menu-Red");
                check(found && colors(ids[1]) == "- #ff6b6b", "the menu gives a clip a colour: " + colors(ids[1]));
                QTest::mouseClick(w, Qt::LeftButton, {}, pt(12, rowY(1, 0.6)));
                QTest::mouseMove(w, pt(12, rowY(1, 0.6))); QTest::keyClick(w, Qt::Key_S); QTest::qWait(120);
                check(colors(ids[1]) == "- #ff6b6b #ff6b6b", "both halves of a split clip keep it: " + colors(ids[1]));
                undo();
                QTest::keyClick(w, Qt::Key_Escape);
                QTest::mouseClick(w, Qt::RightButton, {}, pt(12, rowY(1, 0.6))); QTest::qWait(120);
                check(pick("menu-Colour\u2026") && pick("menu-As its track") && colors(ids[1]) == "- -", "and back to that of its track");
                undo(); undo();
                check(colors(ids[1]) == "- -" && text(ids[1]) == "0+8 in0 out0 glide0 | 8+8 in0 out0 glide0", "colours are undo steps, the clips stay as they were");
            }
            // a part moves by its head, with its clips; a press that does not move still selects them
            {
                auto order = [&] { QStringList l; for (const QVariant& t : ctrl->arrange()["tracks"].toList()) l << t.toMap()["id"].toString(); return l; };
                auto head = [&](int i) { return panel->mapToScene(QPointF(60, rowY(i, 0.26))).toPoint(); };
                QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(60);
                const QStringList was = order();
                const QString lanesWas = QString::fromUtf8(QJsonDocument::fromVariant(lanes()).toJson());
                drag(head(3), head(0) - QPoint(0, 6)); QTest::qWait(150);
                check(order() == QStringList({ was[3], was[0], was[1], was[2] }), "a part dragged by its head goes to the top");
                check(QString::fromUtf8(QJsonDocument::fromVariant(lanes()).toJson()) == lanesWas, "every part keeps its clips");
                check(panel->property("rowFrom").toInt() == -1 && panel->property("sel").toMap().isEmpty(), "the drag is over and selected nothing");
                drag(head(0), head(1) + QPoint(0, 4)); QTest::qWait(150);
                check(order() == QStringList({ was[0], was[3], was[1], was[2] }), "and one place down");
                undo(); undo();
                check(order() == was, "each move is one undo step");
                QTest::mouseClick(w, Qt::LeftButton, {}, head(1)); QTest::qWait(100);
                check(order() == was && panel->property("sel").toMap().size() == 2, "a click on a head selects its clips");
                QTest::keyClick(w, Qt::Key_Escape);
            }
            // the rubber band, from empty bars over two lanes
            QTest::keyClick(w, Qt::Key_Escape);
            drag(pt(18, rowY(2, 0.8)), pt(10, rowY(1, 0.3)));
            check(panel->property("sel").toMap().size() == 2, QString("the rubber band takes the clips it touches (%1)").arg(panel->property("sel").toMap().size()));
            QTest::keyClick(w, Qt::Key_Delete); QTest::qWait(100);
            check(clipsOf(ids[1]).size() == 1 && clipsOf(ids[2]).size() == 1 && clipsOf(ids[0]).size() == 2, "and Delete deletes them");
            // copy a clip of the first bass, click in the lane of the second, paste
            QTest::mouseClick(w, Qt::LeftButton, {}, pt(2.5, rowY(1, 0.6)));
            QTest::keyClick(w, Qt::Key_C, Qt::ControlModifier);
            QTest::mouseClick(w, Qt::LeftButton, {}, pt(20.5, rowY(2, 0.6)));
            QTest::keyClick(w, Qt::Key_V, Qt::ControlModifier); QTest::qWait(100);
            check(text(ids[2]) == "0+8 in0 out0 glide0 | 20+8 in0 out0 glide0" && clipsOf(ids[1]).size() == 1, "a clip pastes into another lane of its kind: " + text(ids[2]));
            QTest::mouseClick(w, Qt::LeftButton, {}, pt(20.5, rowY(3, 0.6)));
            QTest::keyClick(w, Qt::Key_V, Qt::ControlModifier); QTest::qWait(100);
            check(clipsOf(ids[3]).size() == 2 && text(ids[1]).contains("20+8"), "of another kind: into its own lane");
            undo(); undo();
            // Ctrl+B
            QTest::mouseClick(w, Qt::LeftButton, {}, pt(3.5, rowY(0, 0.6)));
            QTest::keyClick(w, Qt::Key_B, Qt::ControlModifier); QTest::qWait(100);
            check(clipsOf(ids[0]).size() == 3 && panel->property("tool").toString() == "select", "Ctrl+B splits, the tool stays");
            undo();
            // snap to four bars
            QTest::keyClick(w, Qt::Key_Escape);
            panel->setProperty("grid", 4);
            drag(pt(10.5, rowY(0, 0.6)), pt(13.5, rowY(0, 0.6)));
            check(text(ids[0]).contains("12+8"), "with Snap 4 a clip lands on a multiple of four: " + text(ids[0]));
            undo();
            panel->setProperty("grid", 1);
            // Ctrl+wheel zooms and the bar under the pointer stays there
            {
                const QPoint p = pt(12, rowY(1, 0.5));
                const double px0 = prop("px");
                for (int i = 0; i < 4; ++i) { QWheelEvent e(p, w->mapToGlobal(p), {}, QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false); QCoreApplication::sendEvent(w, &e); QTest::qWait(20); }
                const int off = std::abs(pt(12, 0).x() - p.x());
                check(prop("px") > px0 * 1.5 && off <= 2, QString("Ctrl+wheel zooms at the pointer (%1 -> %2 px, off by %3)").arg(px0).arg(prop("px"), 0, 'f', 1).arg(off));
                QTest::keyClick(w, Qt::Key_F); QTest::qWait(100);
                check(view()->property("contentX").toDouble() == 0 && pt(16, 0).x() < w->width(), "F shows the whole song again");
            }
            // sections: rename by double-click, a longer one by its right edge, the plus
            {
                auto marks = [&] { QStringList l; for (const QVariant& m : ctrl->arrange()["markers"].toList()) l << m.toMap()["name"].toString() + "@" + m.toMap()["start"].toString() + "+" + m.toMap()["len"].toString(); return l.join(" "); };
                ctrl->run("phase.song.splitSection(8)"); QTest::qWait(150);
                const double sy = prop("laneTop") - 14;
                QTest::mouseDClick(w, Qt::LeftButton, {}, pt(3, sy)); QTest::qWait(150);
                QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
                for (const char ch : std::string("Intro b")) QTest::keyClick(w, ch);
                QTest::keyClick(w, Qt::Key_Return); QTest::qWait(150);
                check(marks().startsWith("Intro b@0+8 "), "double-click renames a section: " + marks());
                drag(pt(8, sy) - QPoint(5, 0), pt(12, sy) - QPoint(5, 0));
                check(marks().startsWith("Intro b@0+12 ") && text(ids[0]) == "0+12 in0 out0 glide0 | 12+8 in0 out0 glide0", "its right edge makes it longer, the clips with it: " + marks() + " / " + text(ids[0]));
                undo();
                check(marks().startsWith("Intro b@0+8 ") && text(ids[0]).startsWith("0+8 "), "in one undo step");
                if (auto* plus = findItem(w->contentItem(), "section-add")) QTest::mouseClick(w, Qt::LeftButton, {}, plus->mapToScene(QPointF(8, 8)).toPoint());
                QTest::qWait(150);
                check(marks().endsWith("New section@16+8"), "the plus adds one at the end: " + marks());
                QTest::mouseClick(w, Qt::RightButton, {}, pt(3, sy)); QTest::qWait(150);
                auto* menu = findItem(w->contentItem(), "contextmenu");
                check(menu && menu->isVisible(), "a right-click on a section opens its menu");
                QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(80);
            }
            // track headers
            {
                auto* on = findItem(w->contentItem(), "head-on"); auto* solo = findItem(w->contentItem(), "head-solo"); auto* level = findItem(w->contentItem(), "head-level");
                auto track0 = [&] { return ctrl->arrange()["tracks"].toList().value(0).toMap(); };
                auto mid = [](QQuickItem* i, double f) { return i->mapToScene(QPointF(i->width() * f, i->height() / 2)).toPoint(); };
                check(on && solo && level, "the headers have On, Solo and a level");
                if (on && solo && level)
                {
                    QTest::mouseClick(w, Qt::LeftButton, {}, mid(on, 0.5)); QTest::qWait(100);
                    const bool off = track0()["off"].toBool();
                    QTest::mouseClick(w, Qt::LeftButton, {}, mid(on, 0.5)); QTest::qWait(100);
                    QTest::mouseClick(w, Qt::LeftButton, {}, mid(solo, 0.5)); QTest::qWait(100);
                    check(off && !track0()["off"].toBool() && track0()["solo"].toBool(), "On and Solo switch");
                    QTest::mouseClick(w, Qt::LeftButton, {}, mid(solo, 0.5)); QTest::qWait(100);
                    const QVariantMap f = track0()["fader"].toMap();
                    auto val = [&] { return ctrl->valuesOf(f["id"].toString())[f["param"].toString()].toDouble(); };
                    const double v0 = val();
                    drag(mid(level, 0.6), mid(level, 0.3));
                    check(val() < v0 - 0.15, QString("the level follows a drag (%1 -> %2)").arg(v0, 0, 'f', 2).arg(val(), 0, 'f', 2));
                }
            }
            // automation: the picker finds a knob by name, the pencil draws a curve
            {
                auto autos = [&] { return ctrl->arrange()["automation"].toList(); };
                if (auto* add = findItem(w->contentItem(), "auto-add")) QTest::mouseClick(w, Qt::LeftButton, {}, add->mapToScene(QPointF(10, 10)).toPoint());
                QTest::qWait(300);
                for (const char ch : std::string("bass cut")) QTest::keyClick(w, ch);
                QTest::keyClick(w, Qt::Key_Return); QTest::qWait(400);
                check(autos().size() == 1, "the picker adds a lane: " + autos().value(0).toMap()["label"].toString());
                if (auto* al = findItem(w->contentItem(), "auto-lane"))
                {
                    panel->forceActiveFocus();
                    QTest::keyClick(w, Qt::Key_B);
                    auto ap = [&](double bar, double fy) { return findItem(w->contentItem(), "auto-lane")->mapToScene(QPointF(bar * prop("px"), al->height() * fy)).toPoint(); };
                    const QPoint a = ap(4, 0.8), b = ap(6, 0.2), c = ap(8, 0.7);
                    QTest::mouseMove(w, a); QTest::mousePress(w, Qt::LeftButton, {}, a);
                    for (int i = 1; i <= 8; ++i) QTest::mouseMove(w, a + (b - a) * i / 8);
                    for (int i = 1; i <= 8; ++i) QTest::mouseMove(w, b + (c - b) * i / 8);
                    QTest::mouseRelease(w, Qt::LeftButton, {}, c); QTest::qWait(150);
                    const int n = autos().value(0).toMap()["points"].toList().size();
                    check(n >= 4 && n <= 24, QString("a freehand curve, thinned out: %1 points").arg(n));
                }
            }
            // playing (with every part off, so the test is silent): the playhead runs and the view goes along until the user scrolls
            {
                ctrl->run("phase.store.get().patch.modules.forEach(function(m){if(['drums','bass','pad'].indexOf(m.type)>=0)phase.actions.toggleTrackOff(m.id)})");
                panel->setProperty("px", 80); view()->setProperty("contentX", 900);
                QTest::qWait(100);
                ctrl->play();
                QTest::qWait(1400);
                const double p0 = prop("playPos"), x0 = view()->property("contentX").toDouble();
                QTest::qWait(400);
                check(p0 >= 0 && prop("playPos") > p0 && x0 < 100, QString("the playhead runs (%1 -> %2) and the view follows").arg(p0).arg(prop("playPos")));
                QMetaObject::invokeMethod(panel, "scrollTo", Q_ARG(QVariant, 900.0));
                QTest::qWait(300);
                check(view()->property("contentX").toDouble() == 900, "but stays where the user scrolls to");
                ctrl->stop();
                QTest::qWait(100);
                check(prop("playPos") < 0, "and it is gone after a stop");
            }
            QTextStream(stdout) << (ok ? "arrange: all ok\n" : "arrange: FAILED\n");
            app.exit(ok ? 0 : 1);
        });
    if (args.contains("--fit-test"))   // a new rack is shown whole, wherever the view was in the old one
        QTimer::singleShot(1200, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            auto* rack = w ? findItem(w->contentItem(), "rack") : nullptr;
            if (!ctrl || !rack) { app.exit(1); return; }
            QTextStream out(stdout);
            bool ok = true;
            auto check = [&](bool cond, const QString& what) { out << (cond ? "  ok   " : "  FAIL ") << what << "\n"; if (!cond) ok = false; };
            auto outside = [&] { // modules that are not wholly in sight
                int n = 0, all = 0;
                const QRectF view = rack->mapRectToScene(QRectF(0, rack->property("topInset").toDouble(), rack->width(), rack->height() - rack->property("topInset").toDouble()));
                std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) { if (r->objectName() == "module") { ++all; n += !view.adjusted(-1, -1, 1, 1).contains(r->mapRectToScene(QRectF(0, 0, r->width(), r->height()))); } for (QQuickItem* c : r->childItems()) walk(c); };
                walk(rack);
                return all > 1 ? n : 999;
            };
            auto zoomIn = [&] { QMetaObject::invokeMethod(rack, "zoomAt", Q_ARG(QVariant, QVariant(QPointF(300, 200))), Q_ARG(QVariant, QVariant(1.4))); QTest::qWait(60); };
            QString wrong;
            for (const char* how : { "R", "phase.actions.randomizeAll('dub')", "phase.actions.randomizeAll('hardstyle')", "phase.actions.randomizeAll('any')", "R", "phase.actions.tidyRack()", "phase.actions.loadFactoryPreset('trance')", "R" })
            {
                zoomIn();
                const int before = outside();
                if (QString(how) == "R") QTest::keyClick(w, Qt::Key_R); else ctrl->run(how);
                QTest::qWait(150);
                if (before == 0 || outside() != 0) wrong += QString(how) + ": " + QString::number(outside()) + " of them outside; ";
            }
            check(wrong.isEmpty(), "zoomed in, then a new rack: all of it is in sight " + wrong);
            // on the way to a module when Random comes
            const QString id = ctrl->layout().value(3).toMap()["id"].toString();
            QMetaObject::invokeMethod(rack, "focusModule", Q_ARG(QVariant, QVariant(id))); QTest::qWait(80);
            QTest::keyClick(w, Qt::Key_R); QTest::qWait(600);
            check(outside() == 0, "Random while the view glides to a module");
            // a module dragged far away, then the fit button's work
            ctrl->run("var m = phase.store.get().patch.modules[2]; phase.actions.moveModule(m.id, 6000, 2500)"); QTest::qWait(100);
            QMetaObject::invokeMethod(rack, "showAll"); QTest::qWait(60);
            check(outside() == 0, "a module that was dragged away is in sight too");
            // what the user does to the view stays when the rack only changes a little
            QTest::keyClick(w, Qt::Key_R); QTest::qWait(150);
            zoomIn();
            const double zoom = rack->property("zoom").toDouble(), pan = rack->property("panX").toDouble();
            QTest::keyClick(w, Qt::Key_N); QTest::keyClick(w, Qt::Key_K); QTest::qWait(150);
            ctrl->run("phase.actions.addModule('lfo', 100, 100)"); QTest::qWait(100);
            check(rack->property("zoom").toDouble() == zoom && rack->property("panX").toDouble() == pan, "Variation, Random knobs and a module more leave the view alone");
            // the part buttons: the view stays where the user has it, and a whole view stays whole
            auto keeps = [&](const QString& js) {
                QTest::keyClick(w, Qt::Key_R); QTest::qWait(150); zoomIn();
                const double z = rack->property("zoom").toDouble(), x = rack->property("panX").toDouble(), y = rack->property("panY").toDouble();
                const QString was = ctrl->eval("phase.serialize()").toString();
                ctrl->run(js); QTest::qWait(150);
                if (ctrl->eval("phase.serialize()").toString() == was) out << "  (nothing changed: " << js << ")\n";
                return rack->property("zoom").toDouble() == z && rack->property("panX").toDouble() == x && rack->property("panY").toDouble() == y;
            };
            QString moved;
            for (const char* js : { "phase.actions.rollPart('drums','replace')", "phase.actions.rollPart('bass','add')", "phase.actions.rollPart('lead','replace')", "phase.actions.rollVoice('atmos','add')", "phase.actions.rollVoice('kick','replace')", "phase.actions.addPart('pad')" })
                if (!keeps(js)) moved += QString(js) + "; ";
            check(moved.isEmpty(), "zoomed in, the part buttons leave the view alone " + moved);
            QTest::keyClick(w, Qt::Key_R); QTest::qWait(150);
            for (int i = 0; i < 3; ++i) { ctrl->run("phase.actions.rollPart('bass','add'); phase.actions.rollPart('lead','add')"); QTest::qWait(150); }
            check(outside() == 0, "with the whole rack on show, added parts come into sight");
            zoomIn(); ctrl->run("phase.actions.rollPart('bass','solo')"); QTest::qWait(150);
            check(outside() == 0, "Solo shows what is left");
            // a low view: Arrange takes most of the window
            QTest::keyClick(w, Qt::Key_3, Qt::ControlModifier | Qt::ShiftModifier); QTest::qWait(200);
            w->resize(w->width(), 700); QTest::qWait(200);
            QTest::keyClick(w, Qt::Key_R); QTest::qWait(250);
            check(outside() == 0, QString("and all of it in a low view, %1 high").arg(rack->height()));
            out << "fit: " << (ok ? "all ok" : "FAILED") << "\n"; out.flush();
            app.exit(ok ? 0 : 1);
        });
    if (args.contains("--split-test"))   // the edge between two views, and the upper edge of Arrange alone. --shot-split=X saves pictures
        QTimer::singleShot(1200, &app, [&engine, &app, args] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!ctrl) { app.exit(1); return; }
            QTextStream out(stdout);
            bool ok = true;
            QString shots;
            for (const QString& a : args) if (a.startsWith("--shot-split=")) shots = a.mid(13);
            auto shot = [&](const char* name) { if (!shots.isEmpty()) { QTest::qWait(250); w->grabWindow().save(shots + name); } };
            auto check = [&](bool cond, const QString& what) { out << (cond ? "  ok   " : "  FAIL ") << what << "\n"; if (!cond) ok = false; };
            auto item = [&](const char* name) { return findItem(w->contentItem(), name); };
            auto rect = [&](QQuickItem* i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
            auto high = [&](const char* name) { auto* i = item(name); return i && i->isVisible() ? i->height() : 0.0; };
            auto drag = [&](QPoint a, int down) {
                QTest::mouseMove(w, a); QTest::mousePress(w, Qt::LeftButton, {}, a);
                for (int i = 1; i <= 20; ++i) { QTest::mouseMove(w, a + QPoint(0, down * i / 20)); QTest::qWait(8); }
                QTest::mouseRelease(w, Qt::LeftButton, {}, a + QPoint(0, down)); QTest::qWait(600);   // (longer than a double click)
            };
            auto edge = [&]() -> QPoint { // the handle on screen
                QPoint p;
                std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) { if (r->objectName() == "split-handle" && r->isVisible()) p = rect(r).center().toPoint(); for (QQuickItem* c : r->childItems()) walk(c); };
                walk(w->contentItem());
                return p;
            };
            auto kept = [&] { return ctrl->eval("JSON.parse(localStorage.getItem('phase.heights') || '{}').arrange || 0").toInt(); };
            const double before = high("frame-arrange"), racks = high("frame-racks");
            check(before == 300 && racks > 150, QString("Arrange under the racks: %1 high").arg(before));
            shot("-two.png");
            drag(edge(), -120);
            check(std::abs(high("frame-arrange") - before - 120) < 3 && std::abs(racks - high("frame-racks") - 120) < 3, QString("the edge drawn up: %1").arg(high("frame-arrange")));
            check(std::abs(kept() - high("frame-arrange")) < 2, QString("and the height is kept: %1").arg(kept()));
            drag(edge() + QPoint(300, 4), 60);
            check(std::abs(high("frame-arrange") - before - 60) < 12, QString("taken far from the grip, drawn down: %1").arg(high("frame-arrange")));
            drag(edge(), int(rect(item("frame-racks")).top()) + 100 - edge().y());
            check(high("frame-racks") >= 149, QString("the racks keep their least: %1").arg(high("frame-racks")));
            const QSize size = w->size();
            w->resize(size.width(), size.height() - 150); QTest::qWait(300);
            check(high("frame-racks") >= 149 && rect(item("frame-arrange")).bottom() < w->height() - 60, "a lower window: both still fit in it");
            w->resize(size); QTest::qWait(300);
            drag(edge(), 2000);
            check(high("frame-arrange") >= 199 && high("frame-arrange") < 215, QString("and so does Arrange: %1").arg(high("frame-arrange")));
            QTest::mouseDClick(w, Qt::LeftButton, {}, edge()); QTest::qWait(300);
            check(high("frame-arrange") == 300 && kept() == 300, "a double click puts the usual height back");
            // Arrange alone
            QTest::keyClick(w, Qt::Key_3, Qt::ControlModifier); QTest::qWait(300);
            const double whole = high("frame-arrange");
            auto* top = item("top-edge");
            check(high("frame-racks") == 0 && whole > 450 && top && top->isVisible(), QString("Arrange alone: %1 high").arg(whole));
            shot("-alone.png");
            drag(rect(top).center().toPoint(), 10);
            check(high("frame-arrange") == whole, "a small move does nothing yet");
            drag(rect(top).center().toPoint(), 260);
            check(std::abs(whole - high("frame-arrange") - 260) < 14 && high("frame-racks") > 200 && !top->isVisible(), QString("its upper edge drawn down: %1, the racks above it %2").arg(high("frame-arrange")).arg(high("frame-racks")));
            shot("-drawn.png");
            const int mine = kept();
            QTest::keyClick(w, Qt::Key_1, Qt::ControlModifier); QTest::qWait(200);
            QTest::keyClick(w, Qt::Key_3, Qt::ControlModifier | Qt::ShiftModifier); QTest::qWait(300);
            check(mine > 0 && std::abs(high("frame-arrange") - mine) < 2, "opened again beside the racks: as high as it was left");
            // the racks go again: with their x, or with the edge drawn all the way up
            auto* x = item("racks-close");
            check(x && x->isVisible(), "the racks have an x");
            if (x) QTest::mouseClick(w, Qt::LeftButton, {}, rect(x).center().toPoint());
            QTest::qWait(300);
            check(high("frame-racks") == 0 && std::abs(high("frame-arrange") - whole) < 2, QString("it closes them, Arrange has the room: %1").arg(high("frame-arrange")));
            QTest::keyClick(w, Qt::Key_1, Qt::ControlModifier | Qt::ShiftModifier); QTest::qWait(300);
            check(high("frame-racks") > 150, "and they come back");
            drag(edge(), int(rect(item("frame-racks")).top()) + 20 - edge().y());
            check(high("frame-racks") == 0 && std::abs(high("frame-arrange") - whole) < 2, "the edge drawn all the way up closes them too");
            check(kept() == mine, "the height from before is kept");
            QTest::keyClick(w, Qt::Key_1, Qt::ControlModifier); QTest::qWait(300);
            check(x && !x->isVisible(), "the racks alone have no x");
            // the rows of Arrange, each with its own height
            QTest::keyClick(w, Qt::Key_3, Qt::ControlModifier); QTest::qWait(300);
            {
                std::vector<QQuickItem*> heads, lanes, brims;
                std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) { if (r->objectName() == "track-head") heads.push_back(r); if (r->objectName() == "lane") lanes.push_back(r); if (r->objectName() == "row-brim") brims.push_back(r); for (QQuickItem* c : r->childItems()) walk(c); };
                walk(item("frame-arrange"));
                check(heads.size() >= 3 && lanes.size() == heads.size() && brims.size() >= heads.size(), QString("%1 tracks").arg(heads.size()));
                const double usual = heads[1]->height(), third = heads[2]->y();
                auto brim = [&](int i) { return rect(brims[(size_t) i]).center().toPoint(); };
                drag(brim(1), 60);
                check(std::abs(heads[1]->height() - usual - 60) < 4 && heads[0]->height() == usual, QString("a track drawn higher: %1 -> %2, the others as before").arg(usual).arg(heads[1]->height()));
                bool level = std::abs(heads[2]->y() - third - 60) < 4;
                for (size_t i = 0; i < heads.size(); ++i) level = level && std::abs(rect(heads[i]).top() - rect(lanes[i]).top()) < 0.6 && heads[i]->height() == lanes[i]->height();
                check(level, "the tracks below make room, names and clips stay side by side");
                shot("-rows.png");
                check(ctrl->eval("Object.keys(phase.arrangement.getView().heights || {}).length").toInt() == 1, "the height is kept");
                const QString second = ctrl->arrange()["tracks"].toList().value(1).toMap()["id"].toString();
                const QPoint name = rect(heads[1]).topLeft().toPoint() + QPoint(60, 10);
                drag(name, int(usual));
                check(ctrl->arrange()["tracks"].toList().value(2).toMap()["id"].toString() == second && heads[2]->height() > usual + 50, "a high track moved down one place keeps its height");
                drag(brim(2), -500);
                check(heads[2]->height() == 28, "not lower than its name");
                QTest::mouseDClick(w, Qt::LeftButton, {}, brim(2)); QTest::qWait(600);
                check(heads[2]->height() == usual, "a double click: the usual height");
                const QPoint a = brim(0);
                QTest::mousePress(w, Qt::LeftButton, Qt::ShiftModifier, a);
                for (int i = 1; i <= 10; ++i) { QMouseEvent e(QEvent::MouseMove, QPointF(a + QPoint(0, 3 * i)), w->mapToGlobal(QPointF(a + QPoint(0, 3 * i))), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier); QCoreApplication::sendEvent(w, &e); }
                QTest::mouseRelease(w, Qt::LeftButton, Qt::ShiftModifier, a + QPoint(0, 30)); QTest::qWait(200);
                bool same = true;
                for (auto* h : heads) same = same && std::abs(h->height() - usual - 30) < 4;
                check(same, "with Shift all tracks change");
            }
            QTest::keyClick(w, Qt::Key_1, Qt::ControlModifier); QTest::keyClick(w, Qt::Key_3, Qt::ControlModifier | Qt::ShiftModifier); QTest::qWait(300);
            // all three
            QTest::keyClick(w, Qt::Key_2, Qt::ControlModifier | Qt::ShiftModifier); QTest::qWait(300);
            if (high("frame-mixer") > 0 && high("frame-arrange") > 0 && high("frame-racks") > 0)
                check(high("frame-mixer") >= 259 && high("frame-arrange") >= 199 && high("frame-racks") >= 149 && rect(item("frame-arrange")).bottom() < w->height() - 60, "all three views fit");
            out << "split: " << (ok ? "all ok" : "FAILED") << "\n"; out.flush();
            app.exit(ok ? 0 : 1);
        });
    if (args.contains("--automation-test"))   // knob menu -> Automate -> lane in Arrange: click adds, drag moves, double-click deletes, Delete removes the selection
        QTimer::singleShot(1500, &app, [&engine, &app, args] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (ctrl) {   // a small rack with one filter, so the first knob is an ordinary automatable one
                ctrl->run("phase.actions.newPatch()");
                ctrl->run("phase.actions.addModule('drums', 100, 400)");
                ctrl->run("phase.actions.addModule('lowpass', 100, 100)");
                QTest::qWait(100);
                if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit");
                QTest::qWait(100);
            }
            QQuickItem* knob = nullptr;   // a knob of a rack module (the master bar has knobs too)
            std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) {
                if (knob) return;
                if (r->objectName() == "module") if (r->property("info").toMap()["type"] == "lowpass") if (auto* k = findItem(r, "knob")) { const QPointF c = k->mapToScene(QPointF(k->width() / 2, k->height() / 2)); if (c.x() > 0 && c.y() > 0 && c.x() < w->width() && c.y() < w->height()) { knob = k; return; } }
                for (QQuickItem* c : r->childItems()) walk(c);
            };
            if (w) walk(w->contentItem());
            if (!ctrl || !knob) { QTextStream(stderr) << "no knob\n"; app.exit(1); return; }
            auto out = [](const QString& s) { QTextStream(stdout) << s << "\n"; };
            auto lanes = [&] { return ctrl->arrange()["automation"].toList(); };
            auto pts = [&] { return lanes().value(0).toMap()["points"].toList(); };
            QTest::mouseClick(w, Qt::RightButton, {}, knob->mapToScene(QPointF(knob->width() / 2, knob->height() / 2)).toPoint());
            QTest::qWait(200);
            auto* menu = findItem(w->contentItem(), "contextmenu");
            out(QString("knob right-click: menu visible %1").arg(menu && menu->isVisible() ? 1 : 0));
            for (const QString& f : args) if (f.startsWith("--shot-menu=")) w->grabWindow().save(f.mid(12));
            if (!menu || !menu->isVisible()) { app.exit(1); return; }
            const QPointF m0(menu->property("mx").toDouble(), menu->property("my").toDouble());
            QTest::mouseClick(w, Qt::LeftButton, {}, menu->mapToScene(m0 + QPointF(40, 6 + 24 + 14)).toPoint());   // heading, then "Automate"
            QTest::qWait(500);
            out(QString("Automate: lanes %1, points %2, knob dot %3").arg(lanes().size()).arg(pts().size()).arg(findItem(w->contentItem(), "knob-auto-dot") ? 1 : 0));
            for (const QString& f : args) if (f.startsWith("--shot-lane=")) w->grabWindow().save(f.mid(12));
            auto* panel = findItem(w->contentItem(), "arrange");
            auto* lane = findItem(w->contentItem(), "auto-lane");
            if (!panel || !lane || lanes().isEmpty()) { out("no automation lane"); app.exit(1); return; }
            const double px = panel->property("px").toDouble();
            auto at = [&](double bar, double fy) { auto* l = findItem(w->contentItem(), "auto-lane"); return l->mapToScene(QPointF(bar * px, l->height() * fy)).toPoint(); };   // the lane item is rebuilt on every change
            const int n0 = pts().size();
            QTest::mouseClick(w, Qt::LeftButton, {}, at(6.01, 0.25));
            QTest::qWait(200);
            QVariantList p1 = pts();
            out(QString("click on the empty lane: points %1 -> %2, new bar %3").arg(n0).arg(p1.size()).arg(p1.size() > 1 ? p1[1].toMap()["bar"].toDouble() : -1));
            const double v1 = p1.value(1).toMap()["v"].toDouble();
            QTest::mousePress(w, Qt::LeftButton, {}, at(6.0, 0.25));
            for (int i = 1; i <= 6; ++i) QTest::mouseMove(w, at(6.0 + i * 0.5, 0.25 + i * 0.08));
            QTest::mouseRelease(w, Qt::LeftButton, {}, at(9.0, 0.25 + 6 * 0.08));
            QTest::qWait(200);
            QVariantList p2 = pts();
            out(QString("drag: bar %1 -> %2, value %3 -> %4").arg(p1.value(1).toMap()["bar"].toDouble()).arg(p2.value(1).toMap()["bar"].toDouble()).arg(v1, 0, 'f', 3).arg(p2.value(1).toMap()["v"].toDouble(), 0, 'f', 3));
            ctrl->run("phase.actions.undo()");
            QTest::qWait(150);
            out(QString("undo: points %1, bar %2").arg(pts().size()).arg(pts().value(1).toMap()["bar"].toDouble()));
            ctrl->run("phase.actions.redo()");
            QTest::qWait(150);
            const double moved = pts().value(1).toMap()["bar"].toDouble();
            QTest::mouseDClick(w, Qt::LeftButton, {}, at(moved, 1 - (pts().value(1).toMap()["v"].toDouble() - lanes().value(0).toMap()["min"].toDouble()) / (lanes().value(0).toMap()["max"].toDouble() - lanes().value(0).toMap()["min"].toDouble())));
            QTest::qWait(200);
            out(QString("double-click on the point: points %1 -> %2").arg(p2.size()).arg(pts().size()));
            // marquee over the whole lane then Delete
            QTest::mousePress(w, Qt::LeftButton, {}, at(30, 0.05));
            for (int i = 1; i <= 8; ++i) QTest::mouseMove(w, at(30 - i * 3.75, 0.05 + i * 0.1));
            QTest::mouseRelease(w, Qt::LeftButton, {}, at(0, 0.95));
            QTest::keyClick(w, Qt::Key_Delete);
            QTest::qWait(200);
            out(QString("marquee + Delete: points %1").arg(pts().size()));
            QTest::keyClick(w, Qt::Key_F);
            QTest::keyClick(w, Qt::Key_H);
            QTest::qWait(50);
            out(QString("keys F / H: tool %1").arg(panel->property("tool").toString()));
            ctrl->run("phase.actions.undo()");
            QTest::qWait(150);
            out(QString("undo of the delete: points %1").arg(pts().size()));
            out(QString("automation: %1").arg(lanes().size() == 1 && menu ? "all ok" : "FAILED"));
            app.exit(lanes().size() == 1 && menu ? 0 : 1);
        });
    if (args.contains("--gui-test"))   // the window around the rack: the sound display's switch, folding the left column, its views, the single-voice part buttons
        QTimer::singleShot(1000, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            auto* rack = w ? findItem(w->contentItem(), "rack") : nullptr;
            if (!ctrl || !rack) { app.exit(1); return; }
            QTextStream out(stdout);
            bool ok = true;
            auto check = [&](bool cond, const QString& what) { out << (cond ? "  ok   " : "  FAIL ") << what << "\n"; if (!cond) ok = false; };
            auto click = [&](const QString& name) {
                auto* it = findItem(w->contentItem(), name);
                if (!it) { check(false, "there is a " + name); return; }
                QTest::mouseClick(w, Qt::LeftButton, {}, it->mapToScene(QPointF(it->width() / 2, it->height() / 2)).toPoint());
                QTest::qWait(150);
            };
            auto shown = [&] { return findItem(w->contentItem(), "scope") != nullptr; };
            auto saved = [&] { return ctrl->eval("phase.settings.get().showScope").toBool(); };
            const double h0 = rack->height();
            check(shown() && saved(), "the sound display is there to begin with");
            click("scope-toggle");
            check(!shown() && !saved(), "a click hides it and the choice is stored");
            check(rack->height() > h0 + 30, QString("the rack gets its room (%1 -> %2)").arg(h0).arg(rack->height()));
            click("scope-toggle");
            check(shown() && saved() && std::abs(rack->height() - h0) < 1, "another click brings it back");
            QTest::keyClick(w, Qt::Key_W); QTest::qWait(150);
            check(!shown(), "W hides it too");
            QTest::keyClick(w, Qt::Key_W); QTest::qWait(150);
            check(shown(), "and shows it");
            const double w0 = rack->width();
            QTest::keyClick(w, Qt::Key_Backslash, Qt::ControlModifier); QTest::qWait(150);
            check(rack->width() > w0 + 100, "Ctrl+\\ folds the left column away");
            QTest::keyClick(w, Qt::Key_Backslash, Qt::ControlModifier); QTest::qWait(150);
            click("view-mixer");
            check(!rack->isVisible(), "the mixer view replaces the racks");
            click("view-racks");
            check(rack->isVisible(), "and the racks come back");
            { // the search field gives the keyboard back
                auto* field = findItem(w->contentItem(), "search");
                auto playing = [&] { return ctrl->property("playing").toBool(); };
                auto typed = [&] { return field ? field->property("text").toString() : QString(); };
                click("search");
                for (const char ch : std::string("kick m")) QTest::keyClick(w, ch);
                QTest::qWait(100);
                check(typed() == "kick m" && !playing(), "typing in the search field, spaces too, stays in it");
                QTest::mouseClick(w, Qt::LeftButton, {}, rack->mapToScene(QPointF(rack->width() - 12, rack->height() - 12)).toPoint()); QTest::qWait(150);
                QTest::keyClick(w, Qt::Key_Space); QTest::qWait(200);
                check(typed() == "kick m" && playing(), "after a click on the rack Space plays and the search stays");
                QTest::keyClick(w, Qt::Key_Space); QTest::qWait(200);
                click("search");
                click("scope-toggle"); click("scope-toggle"); // (a button counts as outside as well)
                QTest::keyClick(w, Qt::Key_Space); QTest::qWait(200);
                check(playing(), "and after a click on a button");
                ctrl->stop();
                click("search");
                QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(100);
                check(typed().isEmpty(), "Escape clears the search");
                auto* settings = findItem(w->contentItem(), "settings");
                QMetaObject::invokeMethod(settings, "open"); QTest::qWait(150);
                check(settings->isVisible(), "the settings open");
                QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(150);
                check(!settings->isVisible(), "and Escape closes them");
            }
            { // the styles, by name: the list does not jump when one is ticked, and goes along with one that is made or renamed
                auto* sm = findItem(w->contentItem(), "style-manager");
                QMetaObject::invokeMethod(sm, "open"); QTest::qWait(150);
                auto* list = findItem(w->contentItem(), "style-list");
                auto call = [&](const char* fn, const QVariantList& a) { QVariant r; QMetaObject::invokeMethod(sm, "call", Q_RETURN_ARG(QVariant, r), Q_ARG(QVariant, QString(fn)), Q_ARG(QVariant, QVariant(a))); QTest::qWait(150); return r; };
                auto seen = [&](const QString& id) {
                    const int at = ctrl->eval("phase.styles.list().findIndex(s => s.id === '" + id + "')").toInt();
                    const double y = at * 33 - list->property("contentY").toDouble();
                    return at >= 0 && y > -1 && y + 32 < list->height() + 1;
                };
                list->setProperty("contentY", 300); QTest::qWait(50);
                call("setHidden", { "dub", true });
                const double y = list->property("contentY").toDouble();
                call("setHidden", { "dub", false });
                check(std::abs(y - 300) < 1 && std::abs(list->property("contentY").toDouble() - 300) < 1, QString("ticking a style leaves the list where it was (%1)").arg(y));
                const QString made = call("save", { QVariantMap { { "label", "Trance (mine)" }, { "base", "trance" } } }).toString();
                sm->setProperty("selected", made);
                call("save", { QVariantMap { { "id", made }, { "label", "Zebra" }, { "base", "trance" } } });
                check(seen(made), "a renamed style is in sight at its new place");
                call("save", { QVariantMap { { "id", made }, { "label", "A first one" }, { "base", "trance" } } });
                check(seen(made) && ctrl->eval("phase.genres()[0].id").toString() == made, "and first in the row when its name comes first");
                sm->setProperty("selected", "");
                call("remove", { made });
                QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(150);
                check(!sm->isVisible(), "Escape closes the styles");
            }
            {
                auto* scope = findItem(w->contentItem(), "scope");
                const double wide = scope ? scope->width() : 0;
                int moved = 0, changes = 0, last = -1;
                ctrl->play();
                for (int i = 0; i < 120 && scope; ++i)
                {
                    QTest::qWait(25);
                    if (std::abs(scope->width() - wide) > 0.01) ++moved;
                    if (ctrl->voices() != last) ++changes, last = ctrl->voices();
                }
                ctrl->stop();
                check(scope && moved == 0 && changes > 3, QString("the bar keeps still while the voice count runs (%1 changes)").arg(changes));
            }
            ctrl->setSetting("cableStyle", "curved");   // (start from hanging cables)
            QTest::keyClick(w, Qt::Key_L); QTest::qWait(200);
            {
                const QVariantMap routes = rack->property("routes").value<QJSValue>().toVariant().toMap();
                check(ctrl->eval("phase.settings.get().cableStyle").toString() == "tidy" && routes.size() == rack->property("cables").toList().size() && routes.size() > 10, QString("L tidies the cables: %1 routes").arg(routes.size()));
            }
            QTest::keyClick(w, Qt::Key_M); QTest::qWait(100);
            check(ctrl->eval("phase.settings.get().metronome").toBool(), "M switches the metronome on");
            QTest::keyClick(w, Qt::Key_M); QTest::qWait(100);
            ctrl->run("phase.actions.newPatch()");
            QTest::qWait(150);
            for (const char* v : { "kick", "hat", "atmos" })
            {
                const int n = ctrl->layout().size();
                click(QString("part-") + v);
                check(ctrl->layout().size() > n, QString("the %1 button adds one to an empty rack (%2 -> %3 modules)").arg(v).arg(n).arg(ctrl->layout().size()));
            }
            out << (ok ? "gui: all ok\n" : "gui: FAILED\n");
            out.flush();
            app.exit(ok ? 0 : 1);
        });
    for (const QString& arg : args) if (arg.startsWith("--bake-panels="))   // a picture of every module as it comes from the list, for the list itself (scripts/bake-panels.sh)
        QTimer::singleShot(1500, &app, [&, dir = arg.mid(14)] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            auto* ctrl = w->findChild<EngineController*>();
            auto* rack = findItem(w->contentItem(), "rack");
            int n = 0;
            for (const QString& type : ctrl->eval("phase.categories.map(c => c.list.map(m => m.type).join()).join()").toString().split(','))
            {
                ctrl->run("phase.actions.clearRack()");
                ctrl->run(QString("phase.actions.addModule('%1', 0, 1200)").arg(type));
                QTest::qWait(60);
                QQuickItem* mod = nullptr;
                std::function<void(QQuickItem*)> look = [&](QQuickItem* it) { if (it->objectName() == "module" && it->property("info").toMap()["type"].toString() == type) mod = it; for (auto* c : it->childItems()) look(c); };
                look(w->contentItem());
                if (!mod) { QTextStream(stdout) << "no panel: " << type << "\n"; continue; }
                QMetaObject::invokeMethod(rack, "clearSelection");
                rack->setProperty("allCables", QVariantList());   // (a new module may come with a cable)
                // drawn at four times its size (not enlarged: the text and lines are made for it) and halved, so that round things are round: twice what the rack has at 100 %
                rack->setProperty("userMoved", true); rack->setProperty("zoom", 4.0);
                rack->setProperty("panX", 40 - mod->x() * 4); rack->setProperty("panY", 60 - mod->y() * 4);
                QTest::mouseMove(w, { 5, 5 }); QTest::qWait(220);
                const auto shot = mod->grabToImage(QSize(qRound(mod->width() * 4), qRound(mod->height() * 4)));
                if (!shot || !QTest::qWaitFor([&] { return !shot->image().isNull(); }, 3000)) { QTextStream(stdout) << "no picture: " << type << "\n"; continue; }
                shot->image().convertToFormat(QImage::Format_RGB32).scaled(qRound(mod->width() * 2), qRound(mod->height() * 2), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(dir + "/" + type + ".jpg", "JPG", 88);
                ++n;
            }
            QTextStream(stdout) << n << " panels\n";
            app.exit(0);
        });
    for (const QString& arg : args) if (arg.startsWith("--bake-racks="))   // a picture of every saved rack (*.json) in a folder, once on dark and once on light (the site cuts the background out)
        QTimer::singleShot(1500, &app, [&, dir = QDir(arg.mid(13))] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            auto* ctrl = w->findChild<EngineController*>();
            auto* rack = findItem(w->contentItem(), "rack");
            auto* theme = engine.singletonInstance<QObject*>("Phase", "Theme");
            if (auto* grid = findItem(w->contentItem(), "rack-grid")) grid->setVisible(false);
            for (const QString& f : dir.entryList({ "*.json" }, QDir::Files, QDir::Name))
            {
                const QString err = ctrl->openFile(QUrl::fromLocalFile(dir.filePath(f)));
                if (!err.isEmpty()) { QTextStream(stdout) << f << ": " << err << "\n"; continue; }
                QTest::qWait(500);
                rack->setProperty("userMoved", false); QMetaObject::invokeMethod(rack, "fit"); QMetaObject::invokeMethod(rack, "clearSelection");
                QTest::mouseMove(w, { 5, 5 });
                for (const bool light : { false, true })
                {
                    theme->setProperty("light", light); QTest::qWait(350);
                    const QImage all = w->grabWindow(); const double r = all.width() / double(w->width());
                    const QPointF at = rack->mapToScene({ 0, 0 });
                    all.copy(QRectF(at.x() * r, (at.y() + 48) * r, rack->width() * r, (rack->height() - 48) * r).toRect()).save(dir.filePath(QFileInfo(f).baseName() + (light ? "-light.png" : "-dark.png")));
                }
                QTextStream(stdout) << f << " modules " << ctrl->layout().size() << "\n";
            }
            app.exit(0);
        });
    if (args.contains("--topbar-test"))   // the top bar with real clicks and drags (window 1400 wide)
        QTimer::singleShot(1500, &app, [&] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            auto* ctrl = w->findChild<EngineController*>();
            bool all = true;
            auto check = [&](bool ok, const QString& what) { all = all && ok; QTextStream(stdout) << (ok ? "  ok   " : "  FAIL ") << what << "\n"; };
            auto click = [&](int x, int ms = 250) { QTest::mouseMove(w, { x, 30 }); QTest::mouseClick(w, Qt::LeftButton, {}, QPoint(x, 30)); QTest::qWait(ms); };
            auto drag = [&](int x, int dy) {
                QTest::mousePress(w, Qt::LeftButton, {}, QPoint(x, 30));
                for (int i = 1; i <= 8; ++i) { QTest::mouseMove(w, { x, 30 + dy * i / 8 }); QTest::qWait(15); }
                QTest::mouseRelease(w, Qt::LeftButton, {}, QPoint(x, 30 + dy)); QTest::qWait(150);
            };
            auto global = [&](const char* k) { return ctrl->globals()[k].toDouble(); };
            auto metro = [&] { return ctrl->eval("phase.settings.get().metronome").toBool(); };
            auto locked = [&] { return ctrl->property("harmony").toMap()["locked"].toBool(); };
            auto theme = [&] { return ctrl->eval("localStorage.getItem('phase.theme')").toString(); };
            click(163, 500); check(ctrl->playing(), "the round button plays");
            click(163); check(!ctrl->playing(), "and stops");
            const double bpm = global("bpm"); drag(232, bpm > 150 ? 20 : -20); check(global("bpm") != bpm, "dragging the tempo");
            const double sw = global("swing"); drag(594, sw > 0.5 ? 20 : -20); check(global("swing") != sw, "dragging the swing");
            const double gr = global("groove"); drag(660, gr > 0.5 ? 20 : -20); check(global("groove") != gr, "dragging the groove");
            const bool m0 = metro(); click(490); check(metro() != m0, "the metronome switches"); click(490); check(metro() == m0, "and back");
            const bool l0 = locked(); click(993); check(locked() != l0, "the lock keeps the chords"); click(993); check(locked() == l0, "and lets go");
            // the panel under it: the styles, the die, variation, knobs, undo, mode and a part
            const QString ids = "phase.store.get().patch.modules.map(m => m.id + m.type + JSON.stringify(m.params)).join()";
            auto press = [&](const QString& name, int ms) { auto* it = findItem(w->contentItem(), name); if (!it) { check(false, "there is a " + name); return; } const QPoint p = it->mapToScene(QPointF(it->width() / 2, it->height() / 2)).toPoint(); QTest::mouseMove(w, p); QTest::mouseClick(w, Qt::LeftButton, {}, p); QTest::qWait(ms); };
            auto at = [&](const QString& name) { auto* it = findItem(w->contentItem(), name); return it ? it->mapToScene(QPointF(it->width() / 2, it->height() / 2)).toPoint() : QPoint(-1, -1); };
            auto rack = [&] { return ctrl->eval(ids).toString(); };
            auto* trance = findItem(w->contentItem(), "style-trance");
            auto tabX = [&] { return trance ? trance->mapToScene(QPointF(trance->width() / 2, 0)).x() : 0.0; };
            {   // the kinds of a style: only where there are any, and Random keeps to the one that is picked
                ctrl->run("phase.actions.randomizeAll('house')"); QTest::qWait(300);
                auto* kind = findItem(w->contentItem(), "kind");
                check(kind && !kind->isVisible(), "House comes in one kind: nothing to choose");
                ctrl->run("phase.actions.randomizeAll('dnb')"); QTest::qWait(300);
                check(kind && kind->isVisible(), "Drum & Bass has kinds");
                const QString before = rack();
                press("kind", 200); press("menu-Calm", 200);
                check(rack() == before, "choosing one leaves the track alone");
                bool calm = ctrl->settings()["kinds"].toMap()["dnb"].toString() == "calm";
                for (int i = 0; i < 4; ++i) { QTest::mouseClick(w, Qt::LeftButton, {}, at("random") - QPoint(60, 0)); QTest::qWait(300); calm = calm && ctrl->eval("phase.store.get().patch.modules.some(m => m.params.style === 'liquid')").toBool(); }
                check(calm && rack() != before, "Random keeps to Calm (" + QString::fromUtf8(QJsonDocument::fromVariant(ctrl->settings()["kinds"]).toJson(QJsonDocument::Compact)) + ")");
                press("kind", 200); press("menu-Any kind", 200);
                check(ctrl->settings()["kinds"].toMap().isEmpty(), "and any kind again");
            }
            check(tabX() > w->width(), "Trance is out of sight to the right (the styles are listed by name)");
            for (int i = 0; i < 40 && tabX() > w->width() - 160; ++i)   // the wheel over the row brings it in
            {
                const QPointF p(w->width() / 2.0, trance->mapToScene(QPointF(0, trance->height() / 2)).y());
                QWheelEvent wheel(p, w->mapToGlobal(p), {}, { 0, -120 }, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(w, &wheel); QTest::qWait(20);
            }
            check(tabX() < w->width() - 100, "the wheel over the styles brings it in");
            press("style-trance", 800); check(ctrl->globals()["genre"].toString() == "trance", "a click on Trance makes a Trance track");
            QString was = rack(); press("random", 800); const QString made = rack(); check(made != was, "the die makes a new track");
            press("random-knobs", 400); check(rack() != made, "random knobs"); press("undo", 400); check(rack() == made, "undo goes back"); press("redo", 400); check(rack() != made, "redo comes again");
            was = rack(); press("variation", 600); check(rack() != was, "variation");
            const int n0 = ctrl->layout().size(); press("mode-add", 250); press("part-bass", 600); check(ctrl->layout().size() > n0, "Add, then Bass: one more bass");
            press("mode-replace", 250); was = rack(); press("part-lead", 600); check(rack() != was, "Replace, then Lead: a new take");
            // the module list: each icon opens its own group, a click on a module adds it
            {
                auto* list = findItem(w->contentItem(), "sidebar");
                QStringList names, seen; QSet<int> places;
                for (const QVariant& g : list->property("groups").toList()) names << g.toMap()["id"].toString();
                if (names.isEmpty()) for (const QVariant& g : list->property("groups").value<QJSValue>().toVariant().toList()) names << g.toMap()["id"].toString();
                for (const QString& n : names) { press("group-" + n, 120); if (list->property("group").toString() == n) seen << n; places << (int) at(("group-" + n)).y(); }
                check(names.size() >= 9 && seen == names && places.size() == names.size(), QString("every icon opens its group: %1 of %2").arg(seen.size()).arg(names.size()));
                press("group-filters", 200); { const QPoint p = at("sbitem-highpass"); QTest::mouseMove(w, p); QTest::qWait(650); auto* look = findItem(w->contentItem(), "module-look"); check(look && look->isVisible() && look->height() > 200, "resting on a module shows it large"); for (const QString& f : args) if (f.startsWith("--shot-look=")) w->grabWindow().save(f.mid(12)); }
                press("list-style", 200); check(!list->property("pictures").toBool(), "the list can show only names"); press("list-style", 200); check(list->property("pictures").toBool(), "and pictures again");
 const int m = ctrl->layout().size(); press("sbitem-highpass", 300); check(ctrl->layout().size() == m + 1, "a click on High-pass adds one");
            }
            press("clear", 400); check(ctrl->layout().size() < 5, "clear empties the rack");
            click(724); auto* menu = findItem(w->contentItem(), "contextmenu"); check(menu && menu->isVisible(), "the key opens its list"); QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(150);
            click(1358); const QString t1 = theme(); click(1358); const QString t2 = theme(); check(t1 != t2 && !t1.isEmpty() && !t2.isEmpty(), "the switch goes " + t1 + ", then " + t2);
            QTextStream(stdout) << (all ? "topbar: all ok" : "topbar: FAILED") << "\n";
            app.exit(all ? 0 : 1);
        });
    if (args.contains("--tip-test"))   // tips stand beside the module or mixer strip they are about, never on it; the large picture in the module list is sharp. --shot-tip=X saves pictures
        QTimer::singleShot(1200, &app, [&engine, &app, args] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            auto* rack = w ? findItem(w->contentItem(), "rack") : nullptr;
            auto* tip = w ? findItem(w->contentItem(), "tip") : nullptr;
            if (!ctrl || !rack || !tip) { QTextStream(stderr) << "no tips\n"; app.exit(1); return; }
            QTextStream out(stdout);
            bool ok = true;
            QString shots;
            for (const QString& a : args) if (a.startsWith("--shot-tip=")) shots = a.mid(11);
            auto check = [&](bool cond, const QString& what) { out << (cond ? "  ok   " : "  FAIL ") << what << "\n"; out.flush(); if (!cond) ok = false; };
            auto rect = [](QQuickItem* i) { return i->mapRectToScene(QRectF(0, 0, i->width(), i->height())); };
            auto all = [&](QQuickItem* in, const QString& name) { QList<QQuickItem*> l; std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) { if (r->objectName() == name && r->isVisible()) l << r; for (auto* c : r->childItems()) walk(c); }; walk(in); return l; };
            auto hover = [&](QQuickItem* i) { QTest::mouseMove(w, { 3, 3 }); QTest::qWait(500); const QPoint c = rect(i).center().toPoint(); QTest::mouseMove(w, c - QPoint(2, 2)); QTest::mouseMove(w, c); return QTest::qWaitFor([&] { return tip->isVisible(); }, 1500); };
            auto shot = [&](const char* name) { if (!shots.isEmpty()) { QTest::qWait(150); w->grabWindow().save(shots + name); } };
            const QRectF window(0, 0, w->width(), w->height());
            for (const char* type : { "adsr", "drums", "bass", "lead" })
            {
                ctrl->run("phase.actions.newPatch()");
                ctrl->run(QString("phase.actions.addModule('%1', 48, 48)").arg(type));
                QTest::qWait(150);
                for (const bool large : { false, true })
                {
                    if (large) rack->setProperty("zoom", rack->property("zoom").toDouble() * 2.2); else QMetaObject::invokeMethod(rack, "fit");
                    QTest::qWait(200);
                    QQuickItem* mod = nullptr;
                    for (auto* m : all(w->contentItem(), "module")) if (m->property("info").toMap()["type"].toString() == type) mod = m;
                    if (!mod) { check(false, QString("no ") + type); break; }
                    const QRectF view = rect(rack);
                    QList<QQuickItem*> knobs;
                    for (auto* k : all(mod, "knob") + all(mod, "fader1")) if (view.contains(rect(k))) knobs << k;
                    if (knobs.isEmpty()) continue;
                    for (int i : { 0, int(knobs.size()) - 1 })
                    {
                        const bool up = hover(knobs[i]);
                        const QRectF t = rect(tip), m = rect(mod), k = rect(knobs[i]);
                        const bool room = m.width() < view.width() - 330 || m.height() < view.height() - 200;   // is there any place beside it?
                        check(up && window.contains(t) && !t.intersects(k) && (!room || !t.intersects(m)), QString("%1%2: the tip of %3 is %4").arg(type, large ? ", zoomed in" : "", knobs[i]->property("label").toString(), !up ? "missing" : t.intersects(k) ? "on the knob" : t.intersects(m) ? "on the module" : "beside it"));
                        if (i == 0 && QString(type) == "bass") shot(large ? "-large.png" : "-fit.png");
                    }
                }
            }
            {   // it says the new value while the wheel turns the knob, and goes away when the hand takes it
                QMetaObject::invokeMethod(rack, "fit"); QTest::qWait(200);
                auto* knob = all(rack, "knob").value(0);
                hover(knob);
                QObject* layer = tip->parentItem();
                const QString before = layer->property("text").toString();
                const QPoint c = rect(knob).center().toPoint();
                QWheelEvent wheel(c, w->mapToGlobal(c), {}, { 0, 120 }, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(w, &wheel); QTest::qWait(150);
                check(tip->isVisible() && layer->property("text").toString() != before, "the tip follows the value: " + layer->property("text").toString().section('\n', 0, 0));
                QTest::mousePress(w, Qt::LeftButton, {}, c); QTest::qWait(60);
                check(!tip->isVisible(), "no tip while the knob is held");
                QTest::mouseRelease(w, Qt::LeftButton, {}, c); QTest::qWait(60);
                if (auto* menu = findItem(w->contentItem(), "contextmenu")) QMetaObject::invokeMethod(menu, "close");
            }
            {   // the large picture of a module: as many pixels as it has on screen
                auto* item = findItem(w->contentItem(), "sbitem-drumseq");
                auto* look = findItem(w->contentItem(), "module-look");
                auto* pic = findItem(w->contentItem(), "module-look-shot");
                if (item && look && pic)
                {
                    QTest::mouseMove(w, { 3, 3 }); QTest::qWait(100);
                    const QPoint c = rect(item).center().toPoint();
                    QTest::mouseMove(w, c - QPoint(2, 2)); QTest::mouseMove(w, c); QTest::qWait(900);
                    const double r = w->effectiveDevicePixelRatio();
                    const QSizeF painted(pic->property("paintedWidth").toDouble() * r, pic->property("paintedHeight").toDouble() * r), source = pic->property("sourceSize").toSizeF();
                    check(look->isVisible() && window.contains(rect(look)) && std::abs(painted.width() - source.width()) < 1.5 && std::abs(painted.height() - source.height()) < 1.5 && QPointF(rect(pic).topLeft().toPoint()) == rect(pic).topLeft(),
                          QString("the large picture has a pixel for each on screen: %1x%2").arg(source.width()).arg(source.height()));
                    auto* about = findItem(look, "module-look-about");
                    auto* hint = findItem(look, "module-look-try");
                    auto* words = findItem(look, "module-look-words");
                    check(about && hint && words && about->property("text").toString().size() > 20 && hint->property("text").toString().size() > 10 && rect(look).contains(rect(words)) && !rect(words).intersects(rect(pic)),
                          "beside it what the module does and something to try, all of it on the card");
                    shot("-look.png");
                    if (auto* list = findItem(w->contentItem(), "sidebar"))
                    {   // every module: the words fit on its card and the card in the window
                        QString wrong;
                        const int count = QQmlExpression(qmlContext(list), list, "categories.reduce((n, c) => n + c.list.length, 0)").evaluate().toInt();
                        for (int i = 0; i < count; ++i)
                        {
                            const QString type = QQmlExpression(qmlContext(list), list, QString("look = categories.reduce((a, c) => a.concat(c.list), [])[%1]; look.type").arg(i)).evaluate().toString();
                            QTest::qWait(5);
                            if (!window.contains(rect(look)) || !rect(look).contains(rect(words)) || rect(pic).width() < 40) wrong += type + " ";
                            if (QStringList { "vca", "harmony", "chorus", "multiseq", "quantizer" }.contains(type)) { QTest::qWait(300); shot(("-look-" + type + ".png").toUtf8().constData()); }
                        }
                        QQmlExpression(qmlContext(list), list, "look = null").evaluate();
                        check(count > 90 && wrong.isEmpty(), QString("the card of each of %1 modules fits %2").arg(count).arg(wrong));
                    }
                }
                else check(false, "no large picture");
            }
            out << "tips: " << (ok ? "all ok" : "FAILED") << "\n"; out.flush();
            app.exit(ok ? 0 : 1);
        });
    if (args.contains("--panel-test"))   // every kind of control on the module panels: knob, slider, switch, selector, step cells, note grid
        QTimer::singleShot(1000, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!ctrl) { app.exit(1); return; }
            QTextStream out(stdout);
            bool ok = true;
            auto check = [&](bool cond, const QString& what) { out << (cond ? "  ok   " : "  FAIL ") << what << "\n"; if (!cond) ok = false; };
            QQuickItem* mod = nullptr;
            auto show = [&](const QString& type) {
                ctrl->run("phase.actions.newPatch()");
                ctrl->run("phase.actions.addModule('" + type + "', 48, 48)");
                QTest::qWait(120);
                if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit");
                QTest::qWait(120);
                mod = nullptr;
                std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) { if (r->objectName() == "module" && r->property("info").toMap()["type"].toString() == type) mod = r; for (QQuickItem* c : r->childItems()) if (!mod) walk(c); };
                walk(w->contentItem());
            };
            auto at = [&](double x, double y) { return mod->mapToScene(QPointF(x, y)).toPoint(); };
            auto ctl = [&](const char* id) { const QVariantMap c = mod->property("face").toMap()["controls"].toMap()[id].toMap(); return at(c["x"].toDouble(), c["y"].toDouble()); };
            auto js = [&](const QString& e) { return ctrl->eval("(function(m){return " + e + "})(phase.store.get().patch.modules.filter(m => m.type !== 'output')[0])").toString(); };
            auto drag = [&](QPoint a, int up) { QTest::mousePress(w, Qt::LeftButton, {}, a); for (int i = 1; i <= std::abs(up); ++i) QTest::mouseMove(w, a - QPoint(0, up > 0 ? i : -i)); QTest::mouseRelease(w, Qt::LeftButton, {}, a - QPoint(0, up)); QTest::qWait(60); };
            auto click = [&](QPoint p) { QTest::mouseClick(w, Qt::LeftButton, {}, p); QTest::qWait(80); };

            show("adsr");
            const double sus = js("m.params.sustain").toDouble();
            drag(ctl("sustain"), 25);
            check(js("m.params.sustain").toDouble() > sus, "a slider follows the mouse");
            click(ctl("long"));
            check(js("m.params.long") == "true", "a switch turns on");
            show("clock");
            const double bpm = js("phase.store.get().patch.bpm").toDouble();
            drag(ctl("_bpm"), 20);
            check(js("phase.store.get().patch.bpm").toDouble() > bpm, "the main knob turns (BPM)");
            show("lpg");
            const QString mode = js("m.params.mode");
            click(ctl("mode"));
            check(js("m.params.mode") != mode, "a click steps a selector: " + js("m.params.mode"));
            show("vca");
            const QString curve = js("m.params.exp");
            click(ctl("exp"));
            check(js("m.params.exp") != curve, "a lamp button switches: " + js("m.params.exp"));
            show("distortion");
            click(ctl("mode"));
            auto* menu = findItem(w->contentItem(), "contextmenu");
            check(menu && menu->isVisible(), "a selector with many positions opens its list");
            click(QPoint(w->width() - 40, w->height() / 2)); // (closes the list)
            show("sliderseq");
            const QVariantMap bank = mod->property("face").toMap()["banks"].toMap();
            const QVariantList bankRows = bank["rows"].toList();
            const double col = (bank["w"].toDouble() - 6) / 8;
            click(at(bank["x"].toDouble() + col * 1.5, bankRows[0].toMap()["y"].toDouble() + 8));
            check(js("m.params.s2").toDouble() > 0.9, "a click puts a step's slider there: " + js("m.params.s2"));
            const QString gate = js("m.params.g3");
            click(at(bank["x"].toDouble() + col * 2.5, bankRows[1].toMap()["y"].toDouble() + 10));
            check(js("m.params.g3") != gate, "a click switches a step's gate");
            show("seq16");
            const QVariantMap g = mod->property("face").toMap()["widget"].toMap();
            const double gx = g["x"].toDouble(), gy = g["y"].toDouble(), gw = g["w"].toDouble(), gh = g["h"].toDouble();
            click(at(gx + 32 + (gw - 50) / 32, gy + 27));
            check(js("m.pattern.steps[0].deg") == "12", "the note grid sets a note: " + js("m.pattern.steps[0].deg"));
            const QString on = js("m.pattern.steps[0].w > 0");
            click(at(gx + 32 + (gw - 50) / 32, gy + gh - 10));
            check(js("m.pattern.steps[0].w > 0") != on, "a gate cell switches the step");
            show("drumseq");
            const QVariantMap d = mod->property("face").toMap()["widget"].toMap();
            const QString hit = js("m.pattern.lanes.snare.w[0] > 0");
            const double lane = (d["h"].toDouble() - 24) / 6;
            click(at(d["x"].toDouble() + 28 + (d["w"].toDouble() - 46) / 32, d["y"].toDouble() + 24 + lane * 1.5));
            check(js("m.pattern.lanes.snare.w[0] > 0") != hit, "a drum cell toggles");
            const QMap<QString, QPair<QString, QString>> pictures { { "adsr", { "sustain", "" } }, { "compressor", { "makeup", "attack" } }, { "duck", { "depth", "thresh" } } };
            for (auto it = pictures.begin(); it != pictures.end(); ++it) // the curve of a module: its knobs change it, nothing else does
            {
                show(it.key());
                auto* pic = findItem(mod, "shape");
                if (!pic) { check(false, it.key() + " has a picture"); continue; }
                const QString id = mod->property("info").toMap()["id"].toString();
                const int before = pic->property("drawn").toInt();
                ctrl->setParam(id, it->first, it->first == "makeup" ? 20.0 : 0.13); QTest::qWait(40);
                const int after = pic->property("drawn").toInt();
                if (it->second != "") { ctrl->setParam(id, it->second, 0.21); QTest::qWait(40); }
                check(before > 0 && after == before + 1 && pic->property("drawn").toInt() == after, QString("%1: %2 redraws the picture once%3").arg(it.key(), it->first, it->second == "" ? "" : ", " + it->second + " does not"));
            }
            for (const char* type : { "kick", "deepkick", "hardkick", "snare", "asnare", "clap", "aclap", "hat", "metal", "perc", "fmdrum", "tremolo", "delay", "reverb", "drone", "noise", "resonator",
                                      "voiceprint", "warmwash", "chorus", "flanger", "stumble", "xmod", "lpg", "vca", "lfo", "risefall", "gaterule", "funnel", "quantizer" })
            {
                show(type);
                auto* live = findItem(mod, "scope-view");
                QTest::qWait(60);
                if (!live || live->property("loudest").toDouble() > 1e-9) check(false, QString(type) + " has a display for its sound, at rest" + (live ? ": " + QString::number(live->property("loudest").toDouble()) : ": none"));
            }
            { // the displays follow the sound: alive while it plays, still when it does not
                ctrl->run("phase.actions.newPatch()");
                ctrl->run("phase.actions.loadFactoryPreset('krautrock')");
                check(ctrl->run("phase.store.updatePatch(p => Object.assign({}, p, { song: Object.assign({}, p.song, { enabled: false }) }))").isEmpty(), "the song is off: every part from the first bar");
                QTest::qWait(400);
                std::vector<QQuickItem*> views, dots;
                std::function<void(QQuickItem*)> find = [&](QQuickItem* r) { if (r->objectName() == "scope-view") views.push_back(r); if (r->objectName() == "shape-dot") dots.push_back(r); for (QQuickItem* c : r->childItems()) find(c); };
                find(w->contentItem());
                auto drawn = [&] { int n = 0; for (auto* v : views) n += v->property("drawn").toInt(); return n; };
                auto loud = [&] { int n = 0; for (auto* v : views) n += v->property("loudest").toDouble() > 0.01; return n; };
                check(views.size() >= 5 && dots.size() >= 1 && loud() == 0, QString("%1 displays, silent before it plays").arg(views.size()));
                ctrl->play();
                int seen = 0;
                std::set<QQuickItem*> heard;   // loud at some time: not every part is loud at the same moment
                std::set<int> places;
                for (int i = 0; i < 150; ++i)
                {
                    QTest::qWait(20);
                    for (auto* v : views) if (v->property("loudest").toDouble() > 0.01) heard.insert(v);
                    for (auto* d : dots) if (d->isVisible()) ++seen, places.insert((int) d->x());
                }
                const int busy = drawn();
                QTest::qWait(300);
                check(heard.size() == views.size() && drawn() > busy, QString("%1 of them show their sound while it plays").arg(heard.size()));
                check(seen > 10 && places.size() > 5, QString("the dot runs along the envelope (%1 places)").arg(places.size()));
                ctrl->stop();
                int rest = -1;
                for (int i = 0; i < 24 && rest != drawn(); ++i) { rest = drawn(); QTest::qWait(500); }   // (the reverb rings on)
                QTest::qWait(500);
                bool gone = true;
                for (auto* d : dots) gone = gone && !d->isVisible();
                check(loud() == 0 && drawn() == rest && gone, "all still again after the stop, and nothing is drawn any more");
            }
            out << (ok ? "panels: all ok\n" : "panels: FAILED\n");
            out.flush();
            app.exit(ok ? 0 : 1);
        });
    if (args.contains("--acid-test"))   // the acid synth's own panel: turn the big dial, step a switch by click and by drag, pick a wave
        QTimer::singleShot(1000, &app, [&engine, &app, args] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!ctrl) { app.exit(1); return; }
            QTextStream out(stdout);
            bool ok = true;
            auto check = [&](bool cond, const QString& what) { out << (cond ? "  ok   " : "  FAIL ") << what << "\n"; if (!cond) ok = false; };
            ctrl->run("phase.actions.newPatch()");
            ctrl->run("phase.actions.addModule('acid', 48, 48)");
            QTest::qWait(150);
            if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit");
            QTest::qWait(150);
            QQuickItem* mod = nullptr;
            std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) { if (r->objectName() == "module" && r->property("info").toMap()["type"] == "acid") mod = r; for (QQuickItem* c : r->childItems()) if (!mod) walk(c); };
            walk(w->contentItem());
            if (!mod) { out << "no acid module\n"; app.exit(1); return; }
            auto at = [&](double x, double y) { return mod->mapToScene(QPointF(x, y)).toPoint(); };
            auto val = [&](const char* k) { return ctrl->eval(QString("phase.store.get().patch.modules.filter(m => m.type === 'acid')[0].params.%1").arg(k)).toString(); };
            auto drag = [&](QPoint a, int up) { QTest::mousePress(w, Qt::LeftButton, {}, a); for (int i = 1; i <= up; ++i) QTest::mouseMove(w, a - QPoint(0, i)); QTest::mouseRelease(w, Qt::LeftButton, {}, a - QPoint(0, up)); QTest::qWait(60); };
            const double before = val("cutoff").toDouble();
            drag(at(276, 142), 40);
            check(val("cutoff").toDouble() > before, "dragging the big dial opens the cutoff");
            const QString sweep = val("fsweep");
            QTest::mouseClick(w, Qt::LeftButton, {}, at(59, 382));
            QTest::qWait(60);
            check(val("fsweep") != sweep && val("fsweep") != "undefined", "a click steps SWEEP on: " + val("fsweep"));
            drag(at(131, 382), 130);
            check(val("muffler") == "2", "a slow drag turns MUFFLER all the way: " + val("muffler"));
            QTest::mouseClick(w, Qt::LeftButton, {}, at(59, 314));
            QTest::qWait(60);
            check(val("softatk") == "true", "a click switches SOFT ATK on");
            QTest::mouseClick(w, Qt::LeftButton, {}, at(364, 382 - 16 - 14 + 18 + 12));
            QTest::qWait(60);
            check(val("wave") == "square", "the SQR ring picks the square wave: " + val("wave"));
            // the Acid Seq: LENGTH past 16 brings a button for each bar, and the grid edits the bar that is shown
            ctrl->run("phase.actions.newPatch()");
            ctrl->run("phase.actions.setParam(phase.actions.addModule('acidseq', 48, 48), 'length', 64)");
            QTest::qWait(150);
            if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit");
            QTest::qWait(150);
            mod = nullptr;
            std::function<void(QQuickItem*)> find = [&](QQuickItem* r) { if (r->objectName() == "module" && r->property("info").toMap()["type"] == "acidseq") mod = r; for (QQuickItem* c : r->childItems()) if (!mod) find(c); };
            find(w->contentItem());
            if (!mod) { out << "no acidseq module\n"; app.exit(1); return; }
            auto deg = [&](int step) { return ctrl->eval(QString("phase.store.get().patch.modules.filter(m => m.type === 'acidseq')[0].pattern.steps[%1].deg").arg(step)).toInt(); };
            const int first = deg(0);
            QTest::mouseClick(w, Qt::LeftButton, {}, at(98, 83));   // bar 2
            QTest::qWait(60);
            QTest::mouseClick(w, Qt::LeftButton, {}, at(71, 146 + 22 + 10));   // the top of its first column
            QTest::qWait(60);
            check(deg(16) == 12 && deg(0) == first, QString("bar 2 of an Acid Seq is edited on its own: %1, bar 1 still %2").arg(deg(16)).arg(deg(0)));
            for (const QString& f : args) if (f.startsWith("--shot-acidseq=")) w->grabWindow().save(f.mid(15));
            // the Quad Seq: a line longer than a bar gets a button for each; bar 2 is bar 1 again until it is edited
            ctrl->run("phase.actions.newPatch()");
            ctrl->run("phase.actions.addModule('multiseq', 48, 48)");
            QTest::qWait(150);
            if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit");
            QTest::qWait(150);
            const QString quad = "phase.store.get().patch.modules.filter(m => m.type === 'multiseq')[0]";
            auto* bars = findItem(w->contentItem(), "quadBars");
            auto* grid = findItem(w->contentItem(), "quadGrid");
            check(bars && grid && !bars->isVisible(), "a Quad Seq line of one bar has no bar buttons");
            ctrl->run("phase.actions.setParam(" + quad + ".id, 'a_len', 32)"); QTest::qWait(100);
            if (bars && grid)
            {
                auto steps = [&](int i) { return ctrl->eval(quad + QString(".pattern.steps[%1].deg").arg(i)).toInt(); };
                auto count = [&] { return ctrl->eval(quad + ".pattern.steps.length").toInt(); };
                const int was = steps(0), cell = steps(5);
                check(bars->isVisible() && count() == 64, "at 32 steps the buttons are there, and nothing is written yet");
                QTest::mouseClick(w, Qt::LeftButton, {}, bars->mapToScene(QPointF(bars->width() - 13, 10)).toPoint()); QTest::qWait(80);
                QTest::mouseClick(w, Qt::LeftButton, {}, grid->mapToScene(QPointF(32 + (grid->width() - 32) / 32, 32)).toPoint()); QTest::qWait(80);
                check(count() == 128 && steps(64) != was && steps(0) == was && steps(69) == cell, QString("a click in bar 2 changes bar 2 alone: %1 steps, %2 and %3 (was %4)").arg(count()).arg(steps(64)).arg(steps(0)).arg(was));
                for (const QString& f : args) if (f.startsWith("--shot-quad=")) w->grabWindow().save(f.mid(12));
            }
            // Robot Talk: a click on its display and typing gives it words of the user's own
            ctrl->run("phase.actions.newPatch()");
            ctrl->run("phase.actions.addModule('robottalk', 48, 48)");
            QTest::qWait(150);
            if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit");
            QTest::qWait(150);
            auto text = [&] { return ctrl->eval("phase.store.get().patch.modules.filter(m => m.type === 'robottalk')[0].params.text || ''").toString(); };
            auto* field = findItem(w->contentItem(), "spokenText");
            check(field && !field->isVisible(), "Robot Talk shows its four words");
            if (field)
            {
                const QPoint at2 = field->mapToScene(QPointF(field->width() / 2, field->height() / 2)).toPoint();
                const int modules = (int) ctrl->layout().size();
                auto type = [&](const QString& s) { for (const QChar c : s) QTest::keyClick(w, c.toLatin1()); };
                QTest::mouseClick(w, Qt::LeftButton, {}, at2); QTest::qWait(80);
                check(field->isVisible(), "a click opens the field");
                type("rock now"); QTest::keyClick(w, Qt::Key_Return); QTest::qWait(80);   // (R, K, N and the space are also keys of the window)
                check(text() == "rock now" && !field->isVisible() && !ctrl->playing() && (int) ctrl->layout().size() == modules, "typing goes into the field and nowhere else: " + text());
                QTest::mouseClick(w, Qt::LeftButton, {}, at2); QTest::qWait(80);
                type("no"); QTest::keyClick(w, Qt::Key_Escape); QTest::qWait(80);
                check(text() == "rock now", "Escape leaves it as it was");
                for (const QString& f : args) if (f.startsWith("--shot-talk=")) w->grabWindow().save(f.mid(12));
                QTest::mouseClick(w, Qt::LeftButton, {}, at2); QTest::qWait(80);
                QTest::keyClick(w, Qt::Key_Backspace); QTest::keyClick(w, Qt::Key_Return); QTest::qWait(80);
                check(text().isEmpty(), "an emptied field brings the four words back");
            }
            out << (ok ? "acid panel: all ok\n" : "acid panel: FAILED\n");
            out.flush();
            app.exit(ok ? 0 : 1);
        });
    if (args.contains("--multiselect-test"))   // marquee, Shift-click, F, Delete, Ctrl+D and a group drag on a small rack built here
        QTimer::singleShot(1000, &app, [&engine, &app, args] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* rack = w ? findItem(w->contentItem(), "rack") : nullptr;
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!w || !rack || !ctrl) { QTextStream(stderr) << "no rack/controller\n"; app.exit(1); return; }
            QTextStream out(stdout);
            bool ok = true;
            auto check = [&](bool cond, const QString& what) { out << (cond ? "  ok   " : "  FAIL ") << what << "\n"; if (!cond) ok = false; };
            // a rack of our own: the output plus three low-pass filters in a row below it
            ctrl->run("phase.actions.newPatch()");
            for (int i = 0; i < 3; ++i) ctrl->run(QString("phase.actions.addModule('lowpass', %1, 624)").arg(i * 360));
            ctrl->run("phase.actions.moveModule(phase.store.get().patch.modules.filter(m => m.type === 'output')[0].id, 0, 0)");
            QTest::qWait(100);
            QMetaObject::invokeMethod(rack, "clearSelection");
            QMetaObject::invokeMethod(rack, "fit");
            QTest::qWait(100);
            std::vector<QQuickItem*> mods;
            std::function<void(QQuickItem*)> collect = [&](QQuickItem* r) { if (r->objectName() == "module") mods.push_back(r); for (QQuickItem* c : r->childItems()) collect(c); };
            collect(w->contentItem());
            std::sort(mods.begin(), mods.end(), [](QQuickItem* a, QQuickItem* b) { return a->y() != b->y() ? a->y() < b->y() : a->x() < b->x(); });
            const int total = int(mods.size());
            // module items are destroyed and recreated on layout changes: remember ids, re-find the items on every use
            QStringList modIds;
            for (QQuickItem* m : mods) modIds << m->property("info").toMap().value("id").toString();
            auto modItem = [&](int i) -> QQuickItem* {
                QQuickItem* found = nullptr;
                std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) { if (!found && r->objectName() == "module" && r->property("info").toMap().value("id").toString() == modIds[i]) found = r; for (QQuickItem* c : r->childItems()) if (!found) walk(c); };
                walk(w->contentItem());
                return found;
            };
            auto mx = [&](int i) { auto* m = modItem(i); return m ? m->x() : -1e9; };
            auto my = [&](int i) { auto* m = modItem(i); return m ? m->y() : -1e9; };
            out << "modules: " << total << "\n";
            check(total == 4, "4 modules (output + 3 filters)");
            if (total != 4) { app.exit(1); return; }
            auto selCount = [&] { return rack->property("selectionCount").toInt(); };
            auto sceneRect = [&](QQuickItem* m) { return QRectF(m->mapToScene(QPointF(0, 0)), QSizeF(m->width() * rack->property("zoom").toDouble(), m->height() * rack->property("zoom").toDouble())); };
            auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mod = {}) {
                QTest::mousePress(w, Qt::LeftButton, mod, a);
                for (int i = 1; i <= 12; ++i) QTest::mouseMove(w, a + (b - a) * i / 12);
                QTest::mouseRelease(w, Qt::LeftButton, mod, b);
                QTest::qWait(80);
            };
            const QRectF r1 = sceneRect(modItem(1)), r2 = sceneRect(modItem(2)), r3 = sceneRect(modItem(3));   // the three filters, left to right
            // marquee around the first two filters from empty space above-left of them to the gap below-right
            const QPointF rackOrigin = rack->mapToScene(QPointF(0, 0));   // the rack does not start at the window edge: stay inside it
            const QPoint a(std::max(int(r1.left()) - 15, int(rackOrigin.x()) + 3), int(r1.top()) - 15), b(int(r2.right()) + 10, int(r2.bottom()) + 10);
            for (const QString& arg : args)   // --multiselect-shot=file.png: picture of a marquee in progress (button still held)
                if (arg.startsWith("--multiselect-shot="))
                {
                    QTest::mousePress(w, Qt::LeftButton, {}, a);
                    for (int i = 1; i <= 12; ++i) QTest::mouseMove(w, a + (b - a) * i / 12);
                    QTest::qWait(150);
                    w->grabWindow().save(arg.mid(19));
                    QTest::mouseRelease(w, Qt::LeftButton, {}, b);
                    QTest::qWait(80);
                    QMetaObject::invokeMethod(rack, "clearSelection");
                }
            drag(a, b);
            out << "marquee over two filters: " << selCount() << " selected\n";
            check(selCount() == 2, "marquee selects the two modules it touches");
            check(rack->property("marquee").isNull() || !rack->property("marquee").isValid(), "marquee cleared after release");
            // Shift-click on the third filter's header adds it
            QTest::mouseClick(w, Qt::LeftButton, Qt::ShiftModifier, QPoint(int(r3.left()) + int(r3.width() / 2), int(r3.top()) + 15));
            QTest::qWait(80);
            check(selCount() == 3, "shift-click adds a third module");
            // a group drag by one of the selected headers moves all three
            const QPoint head(int(r1.left()) + int(r1.width() / 2), int(r1.top()) + 15);
            const double zoom = rack->property("zoom").toDouble();
            const QVariantMap before = ctrl->layout()[1].toMap();
            const double x0 = mx(1), x2 = mx(3);
            drag(head, head + QPoint(0, 40));
            out << "group drag by 40px at zoom " << zoom << ": module 1 y " << before["y"].toDouble() << "\n";
            check(selCount() == 3, "selection survives a group drag");
            check(mx(1) == x0 && std::abs(my(3) - my(1)) < 1.0 && mx(3) == x2, "group moved together");
            check(std::abs(my(1) - (624 + 40 / zoom)) <= 13.0, "group moved by the drag distance (in steps of the 24 grid)");
            ctrl->run("phase.actions.undo()");
            QTest::qWait(80);
            check(std::abs(my(1) - 624) < 1.0 && std::abs(my(3) - 624) < 1.0, "one undo step puts the whole group back");
            // plain click on the header of a selected module in a multi-selection: drag keeps it; a plain click collapses
            QTest::mouseClick(w, Qt::LeftButton, {}, head);
            QTest::qWait(80);
            check(selCount() == 1, "plain click collapses the selection to that module");
            // Ctrl+A, F (zoom to the selection), Ctrl+D
            QTest::keyClick(w, Qt::Key_A, Qt::ControlModifier);
            check(selCount() == total, "Ctrl+A selects everything");
            QTest::keyClick(w, Qt::Key_Escape);
            check(selCount() == 0, "Esc clears the selection");
            drag(a, b);
            check(selCount() == 2, "marquee again selects two");
            QTest::keyClick(w, Qt::Key_F);
            QTest::qWait(80);
            check(rack->property("userMoved").toBool(), "F zooms to the selection");
            const int n0 = int(ctrl->layout().size());
            QTest::keyClick(w, Qt::Key_D, Qt::ControlModifier);
            QTest::qWait(100);
            check(int(ctrl->layout().size()) == n0 + 2, "Ctrl+D duplicates both");
            check(selCount() == 2, "the copies are selected");
            QTest::keyClick(w, Qt::Key_Delete);
            QTest::qWait(100);
            check(int(ctrl->layout().size()) == n0, "Delete removes the selected copies");
            check(selCount() == 0, "nothing selected after Delete");
            ctrl->run("phase.actions.undo()");
            QTest::qWait(80);
            check(int(ctrl->layout().size()) == n0 + 2, "one undo brings both back");
            out << (ok ? "multiselect: all ok\n" : "multiselect: FAILED\n");
            app.exit(ok ? 0 : 1);
        });
    if (args.contains("--cable-hover-test"))   // hovering a cable lights the jacks at both ends
        QTimer::singleShot(1000, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* rack = w ? findItem(w->contentItem(), "rack") : nullptr;
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!w || !rack || !ctrl) { QTextStream(stderr) << "no rack/controller\n"; app.exit(1); return; }
            QTextStream out(stdout);
            ctrl->run("phase.actions.newPatch()");
            ctrl->run("phase.actions.addModule('noise', 0, 400)");   // a free-running generator is cabled to the output
            ctrl->run("phase.actions.moveModule(phase.store.get().patch.modules.filter(m => m.type === 'output')[0].id, 700, 400)");
            QTest::qWait(100);
            QMetaObject::invokeMethod(rack, "fit");
            QTest::qWait(100);
            auto hot = [&] {
                int n = 0;
                std::function<void(QQuickItem*)> walk = [&](QQuickItem* r) { if (r->objectName() == "jack-hot" && r->isVisible()) ++n; for (QQuickItem* c : r->childItems()) walk(c); };
                walk(w->contentItem());
                return n;
            };
            const QVariantList cables = ctrl->cables();
            if (cables.isEmpty()) { out << "no cable in the test rack\n"; app.exit(1); return; }
            const QVariantMap c = cables[0].toMap();
            QVariant midv;
            QMetaObject::invokeMethod(rack, "cableMidView", Q_RETURN_ARG(QVariant, midv), Q_ARG(QVariant, c));
            const QPoint at = rack->mapToScene(midv.toPointF()).toPoint();
            const int h0 = hot();
            QTest::mouseMove(w, at - QPoint(60, 60));
            QTest::mouseMove(w, at);
            QTest::qWait(100);
            const int h1 = hot();
            QTest::mouseMove(w, rack->mapToScene(QPointF(rack->width() / 2, 60)).toPoint());
            QTest::qWait(100);
            const int h2 = hot();
            out << "hot jacks: before " << h0 << ", on the cable " << h1 << " (expect 2), after leaving " << h2 << "\n";
            // right-click: the menu's Go to source / Go to destination glide to the module at that end, select and light it
            bool went = true;
            auto* menu = findItem(w->contentItem(), "contextmenu");
            for (const char* end : { "from", "to" })
            {
                QMetaObject::invokeMethod(rack, "fit");
                QTest::qWait(100);
                QMetaObject::invokeMethod(rack, "cableMidView", Q_RETURN_ARG(QVariant, midv), Q_ARG(QVariant, c));
                QTest::mouseClick(w, Qt::RightButton, {}, rack->mapToScene(midv.toPointF()).toPoint());
                QTest::qWait(100);
                const int row = QByteArray(end) == "from" ? 0 : 1; // under the 24 px heading, 28 px each
                const bool open = menu && menu->isVisible();
                const auto shot = [&](const char* name) { for (const QString& f : app.arguments()) if (row == 0 && f.startsWith(name)) w->grabWindow().save(f.mid((int) strlen(name))); };
                shot("--shot-menu=");
                if (open) QTest::mouseClick(w, Qt::LeftButton, {}, menu->mapToScene(QPointF(menu->property("mx").toDouble() + 40, menu->property("my").toDouble() + 6 + 24 + 28 * row + 14)).toPoint());
                QTest::qWait(600);
                shot("--shot-lit=");
                const QString id = c[end].toMap()["module"].toString();
                auto* lit = findItem(w->contentItem(), "lit-module");
                const QPointF mid = lit ? rack->mapFromItem(lit, QPointF(lit->width() / 2, lit->height() / 2)) : QPointF();
                const bool ok = open && rack->property("selectedId").toString() == id && lit && lit->isVisible() && std::abs(mid.x() - rack->width() / 2) < 3 && hot() == 2;
                out << "right-click, go to " << (row == 0 ? "source" : "destination") << ": " << (ok ? "ok" : "FAILED") << "\n";
                went = went && ok;
                QTest::mouseMove(w, rack->mapToScene(QPointF(rack->width() / 2, 60)).toPoint());
                QTest::qWait(2100);
            }
            went = went && hot() == 0;
            const bool all = went && h0 == 0 && h1 == 2 && h2 == 0;
            out << (all ? "cable hover: all ok\n" : "cable hover: FAILED\n");
            app.exit(all ? 0 : 1);
        });
    if (args.contains("--dialog-wheel-test"))   // with --dialog=settings: scrolling over the dialog must not zoom the rack behind it
        QTimer::singleShot(1000, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* rack = w ? findItem(w->contentItem(), "rack") : nullptr;
            if (!w || !rack) { app.exit(1); return; }
            const QPoint pt = rack->mapToScene(QPointF(rack->width() - 40, 60)).toPoint();   // on the dimmed background
            const double z0 = rack->property("zoom").toDouble();
            QWheelEvent ev(QPointF(pt), QPointF(w->mapToGlobal(pt)), {}, QPoint(0, 120), Qt::NoButton, {}, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(w, &ev);
            QTest::qWait(100);
            const double z1 = rack->property("zoom").toDouble();
            QTextStream(stdout) << "wheel with a dialog open: zoom " << z0 << " -> " << z1 << (z0 == z1 ? " (unchanged)" : " (CHANGED)") << "\n";
            app.exit(z0 == z1 ? 0 : 1);
        });
    if (args.contains("--drag-test"))
        QTimer::singleShot(1000, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* rack = w ? findItem(w->contentItem(), "rack") : nullptr;
            auto* knob = w ? findItem(w->contentItem(), "knob") : nullptr;
            if (!w || !rack || !knob) { QTextStream(stderr) << "no knob/rack found\n"; app.exit(1); return; }
            const QPoint at = knob->mapToScene(QPointF(27, 19)).toPoint();
            const double v0 = knob->property("value").toDouble(), panX0 = rack->property("panX").toDouble(), zoom0 = rack->property("zoom").toDouble();
            QTest::mousePress(w, Qt::LeftButton, {}, at);
            for (int i = 1; i <= 20; ++i) QTest::mouseMove(w, at - QPoint(0, i * 4));
            QTest::mouseRelease(w, Qt::LeftButton, {}, at - QPoint(0, 80));
            QTest::qWait(100);
            const double v1 = knob->property("value").toDouble();
            QTextStream(stdout) << "knob drag up 80px: value " << v0 << " -> " << v1 << ", rack panX " << panX0 << " -> " << rack->property("panX").toDouble() << " (must not move)\n";
            // wheel over the knob changes the knob, not the zoom
            QWheelEvent wheel(QPointF(at), QPointF(w->mapToGlobal(at)), {}, QPoint(0, 120), Qt::NoButton, {}, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(w, &wheel);
            QTest::qWait(100);
            QTextStream(stdout) << "wheel on knob: value " << v1 << " -> " << knob->property("value").toDouble() << ", zoom " << zoom0 << " -> " << rack->property("zoom").toDouble() << " (must not change)\n";
            {   // wheel on empty background zooms the rack around the pointer
                const QPoint empty = rack->mapToScene(QPointF(rack->width() - 40, 60)).toPoint();
                const double z0 = rack->property("zoom").toDouble();
                QWheelEvent zoomWheel(QPointF(empty), QPointF(w->mapToGlobal(empty)), {}, QPoint(0, 120), Qt::NoButton, {}, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(w, &zoomWheel);
                QTest::qWait(100);
                // and over a module (header, body corner) and a cable gap
                if (auto* mod = findItem(w->contentItem(), "module"))
                    for (const QPointF off : { QPointF(40, 14), QPointF(mod->width() - 6, mod->height() - 6), QPointF(mod->width() / 2, mod->height() / 2) })
                    {
                        const QPoint pt = mod->mapToScene(off).toPoint();
                        const double zb = rack->property("zoom").toDouble();
                        QWheelEvent ev(QPointF(pt), QPointF(w->mapToGlobal(pt)), {}, QPoint(0, 120), Qt::NoButton, {}, Qt::NoScrollPhase, false);
                        QCoreApplication::sendEvent(w, &ev);
                        QTest::qWait(60);
                        QTextStream(stdout) << "wheel over module at (" << off.x() << "," << off.y() << "): zoom " << zb << " -> " << rack->property("zoom").toDouble() << "\n";
                    }
                QTextStream(stdout) << "wheel on empty rack: zoom " << z0 << " -> " << rack->property("zoom").toDouble() << " (must grow)\n";
                QMetaObject::invokeMethod(rack, "fit");   // the wheel zoomed in: fit the rack again so the later clicks land on the modules
                QTest::qWait(60);
            }
            // drag on empty background pans the rack
            const QPoint empty = rack->mapToScene(QPointF(24, rack->height() - 70)).toPoint(); // open rack space, bottom left
            QTest::mousePress(w, Qt::LeftButton, {}, empty);
            for (int i = 1; i <= 10; ++i) QTest::mouseMove(w, empty + QPoint(i * 5, 0));
            QTest::mouseRelease(w, Qt::LeftButton, {}, empty + QPoint(50, 0));
            QTest::qWait(100);
            QTextStream(stdout) << "background drag right 50px: panX " << panX0 << " -> " << rack->property("panX").toDouble() << "\n";
            // dragging a module by its header moves it (through the logic) without rebuilding the rack
            auto* ctrl = w->findChild<EngineController*>();
            int rebuilt = 0;
            if (ctrl) QObject::connect(ctrl, &EngineController::structureChanged, [&] { ++rebuilt; });
            auto* mod = findItem(w->contentItem(), "module");
            const double mx0 = mod->x(), my0 = mod->y(), zoom = rack->property("zoom").toDouble();
            const QPoint head = mod->mapToScene(QPointF(70, 15)).toPoint();
            QTest::mousePress(w, Qt::LeftButton, {}, head);
            for (int i = 1; i <= 10; ++i) QTest::mouseMove(w, head + QPoint(i * 6, i * 4));
            QTest::mouseRelease(w, Qt::LeftButton, {}, head + QPoint(60, 40));
            QTest::qWait(100);
            QTextStream(stdout) << "module drag by (60,40) px at zoom " << zoom << ": x " << mx0 << " -> " << mod->x() << " (expect +" << 60 / zoom << "), y " << my0 << " -> " << mod->y() << " (expect +" << 40 / zoom << "), rack rebuilt " << rebuilt << " times\n";
            ctrl->run("phase.actions.undo()");
            QTest::qWait(50);
            // cables: lift an existing cable off its input jack (it goes), then drag it from the output back onto the input
            {
                const QVariantList cables = ctrl->cables(), layout = ctrl->layout();
                // all module items (to find jacks that nothing else covers: random racks overlap modules)
                std::vector<QQuickItem*> mods;
                std::function<void(QQuickItem*)> collect = [&](QQuickItem* r) {
                    if (r->objectName() == "module") mods.push_back(r);
                    for (QQuickItem* c : r->childItems()) collect(c);
                };
                collect(w->contentItem());
                auto itemFor = [&](const QString& id) -> QQuickItem* { for (auto* m : mods) if (m->property("info").toMap()["id"].toString() == id) return m; return nullptr; };
                auto exposed = [&](QQuickItem* owner, QPointF scene) {
                    if (!rack->contains(rack->mapFromScene(scene)) || rack->mapFromScene(scene).y() < 50) return false; // outside the rack or under its tabs
                    for (auto* m : mods) if (m != owner && m->contains(m->mapFromScene(scene))) return false;
                    return true;
                };
                QVariantMap cab;
                for (const QVariant& cv : cables)
                {
                    const QVariantMap c = cv.toMap();
                    auto* mi = itemFor(c["from"].toMap()["module"].toString());
                    auto* ti = itemFor(c["to"].toMap()["module"].toString());
                    if (!mi || !ti) continue;
                    auto portScene = [](QQuickItem* it, const QString& pid) { for (const QVariant& pv : it->property("info").toMap()["ports"].toList()) if (pv.toMap()["id"].toString() == pid) return it->mapToScene(QPointF(pv.toMap()["x"].toDouble(), pv.toMap()["y"].toDouble())); return QPointF(-1, -1); };
                    if (exposed(mi, portScene(mi, c["from"].toMap()["port"].toString())) && exposed(ti, portScene(ti, c["to"].toMap()["port"].toString()))) { cab = c; break; }
                }
                if (cab.isEmpty()) QTextStream(stdout) << "cables: no cable with both jacks uncovered in this random rack, skipped\n";
                else {
                std::function<QPoint(QQuickItem*, const QString&, const QString&)> jackScene = [&](QQuickItem* root, const QString& moduleId, const QString& portId) -> QPoint {
                    if (root->objectName() == "module" && root->property("info").toMap()["id"].toString() == moduleId)
                        for (const QVariant& pv : root->property("info").toMap()["ports"].toList())
                            if (pv.toMap()["id"].toString() == portId)
                                return root->mapToScene(QPointF(pv.toMap()["x"].toDouble(), pv.toMap()["y"].toDouble())).toPoint();
                    for (QQuickItem* c : root->childItems())
                    {
                        const QPoint p = jackScene(c, moduleId, portId);
                        if (p != QPoint(-1, -1)) return p;
                    }
                    return QPoint(-1, -1);
                };
                const QPoint in = jackScene(w->contentItem(), cab["to"].toMap()["module"].toString(), cab["to"].toMap()["port"].toString());
                const QPoint out = jackScene(w->contentItem(), cab["from"].toMap()["module"].toString(), cab["from"].toMap()["port"].toString());
                const int n0 = ctrl->cables().size();
                auto dump = [&](const char* when) {
                    QStringList l;
                    for (const QVariant& cv : ctrl->cables()) { const auto c = cv.toMap(); l << c["from"].toMap()["module"].toString().left(5) + ":" + c["from"].toMap()["port"].toString() + ">" + c["to"].toMap()["module"].toString().left(5) + ":" + c["to"].toMap()["port"].toString(); }
                    QTextStream(stdout) << "  [" << when << "] " << l.join(" ") << "\n";
                };
                QTextStream(stdout) << "  testing cable " << cab["from"].toMap()["module"].toString().left(5) << ":" << cab["from"].toMap()["port"].toString() << ">" << cab["to"].toMap()["module"].toString().left(5) << ":" << cab["to"].toMap()["port"].toString() << " in-jack " << in.x() << "," << in.y() << " out-jack " << out.x() << "," << out.y() << "\n";
                dump("before");
                QTest::mousePress(w, Qt::LeftButton, {}, in);
                for (int i = 1; i <= 8; ++i) QTest::mouseMove(w, in + QPoint(0, 30 * i));
                QTest::mouseRelease(w, Qt::LeftButton, {}, in + QPoint(0, 240));
                QTest::qWait(100);
                const int n1 = ctrl->cables().size();
                dump("after lift");
                QTest::mousePress(w, Qt::LeftButton, {}, out);
                for (int i = 1; i <= 8; ++i) QTest::mouseMove(w, out + (in - out) * i / 8);
                QTest::mouseRelease(w, Qt::LeftButton, {}, in);
                QTest::qWait(100);
                QTextStream(stdout) << "cables: " << n0 << " -> lift off input and drop on empty: " << n1 << " -> drag output back onto input: " << ctrl->cables().size() << "\n";
                }
            }
            QTextStream(stdout) << "after undo: x " << mod->x() << ", y " << mod->y() << " (back to " << mx0 << ", " << my0 << ")\n";
            // click selects a module, Delete removes it, undo brings it back; right-click opens the menu
            {
                auto* menu = findItem(w->contentItem(), "contextmenu");
                const int n0 = ctrl->layout().size();
                // a module that can be deleted (not the output): the first one with a "bass" or "drums" type
                std::function<QQuickItem*(QQuickItem*)> pick = [&](QQuickItem* r) -> QQuickItem* {
                    if (r->objectName() == "module" && r->property("info").toMap()["type"].toString() == "drums") return r;
                    for (QQuickItem* c : r->childItems()) if (auto* f = pick(c)) return f;
                    return nullptr;
                };
                auto* target = pick(w->contentItem());
                if (!target) { QTextStream(stdout) << "no drums module in this rack, skipping the delete test\n"; goto done; }
                // click the header where nothing else covers it (random racks sometimes overlap modules)
                const QString wantId = target->property("info").toMap()["id"].toString();
                for (double fx : { 0.5, 0.25, 0.75, 0.9, 0.1 })
                {
                    QTest::mouseClick(w, Qt::LeftButton, {}, target->mapToScene(QPointF(target->width() * fx, 15)).toPoint());
                    if (rack->property("selectedId").toString() == wantId) break;
                }
                QTextStream(stdout) << "selected after click: " << (rack->property("selectedId").toString() == wantId ? "the module" : "ANOTHER module") << "\n";
                QTest::keyClick(w, Qt::Key_Delete);
                QTest::qWait(100);
                const int n1 = ctrl->layout().size();
                ctrl->run("phase.actions.undo()");
                QTest::qWait(100);
                auto* target2 = pick(w->contentItem());
                QTest::mouseClick(w, Qt::RightButton, {}, target2->mapToScene(QPointF(60, 15)).toPoint());
                QTest::qWait(100);
                QTextStream(stdout) << "modules " << n0 << " -> Delete key: " << n1 << " -> undo: " << ctrl->layout().size() << "; right-click menu visible: " << menu->isVisible() << "\n";
            }
            done:;
            // drag a module from the list onto the rack
            {
                QTest::mouseClick(w, Qt::LeftButton, {}, QPoint(5, 5)); // close the menu left open by the previous test
                QTest::qWait(50);
                auto* list = findItem(w->contentItem(), "sidebar");   // searching opens the group a module is in
                auto find = [&](const char* what) { if (list) list->setProperty("query", qstrcmp(what, "lowpass") == 0 ? "low-pass" : what); QTest::qWait(80); return findItem(w->contentItem(), QString("sbitem-") + what); };
                auto* item = find("lowpass");
                const int n0 = ctrl->layout().size();
                if (item)
                {
                    const QPoint from = item->mapToScene(QPointF(40, 15)).toPoint();
                    QTest::mouseClick(w, Qt::LeftButton, {}, from);
                    QTest::qWait(100);
                    QTextStream(stdout) << "click lowpass in the list (adds in the middle): modules " << n0 << " -> " << ctrl->layout().size() << " (item at scene " << from.x() << "," << from.y() << " visible " << item->isVisible() << ")\n";
                    const QPoint to(rack->mapToScene(QPointF(rack->width() / 2, rack->height() * 0.75)).toPoint());
                    QTest::mousePress(w, Qt::LeftButton, {}, from);
                    for (int i = 1; i <= 12; ++i) QTest::mouseMove(w, from + (to - from) * i / 12);
                    QTest::mouseRelease(w, Qt::LeftButton, {}, to);
                    QTest::qWait(100);
                    QTextStream(stdout) << "drag lowpass from the list onto the rack: modules " << n0 << " -> " << ctrl->layout().size() << "\n";
                    // a generator from higher up the list, dragged mostly downwards (a scrollable list must not steal the drag)
                    if (auto* gen = find("noise"))
                    {
                        const int g0 = ctrl->layout().size();
                        const QPoint gf = gen->mapToScene(QPointF(40, 15)).toPoint();
                        const QPoint gt(rack->mapToScene(QPointF(rack->width() * 0.6, rack->height() * 0.9)).toPoint());
                        QTest::mousePress(w, Qt::LeftButton, {}, gf);
                        for (int i = 1; i <= 12; ++i) QTest::mouseMove(w, gf + (gt - gf) * i / 12);
                        QTest::mouseRelease(w, Qt::LeftButton, {}, gt);
                        QTest::qWait(100);
                        QTextStream(stdout) << "drag noise from the list downwards onto the rack: modules " << g0 << " -> " << ctrl->layout().size() << "\n";
                        if (ctrl->layout().size() <= g0) { app.exit(6); return; }
                    }

                }
            }
            // click on a cable removes it, a right-click opens its menu (a cable whose middle no module covers)
            {
                std::vector<QQuickItem*> mods;
                std::function<void(QQuickItem*)> collect = [&](QQuickItem* r) { if (r->objectName() == "module") mods.push_back(r); for (QQuickItem* c : r->childItems()) collect(c); };
                collect(w->contentItem());
                const QVariantList cables = ctrl->cables();
                QPoint at(-1, -1);
                for (const QVariant& cv : cables)
                {
                    QVariant mid;
                    QMetaObject::invokeMethod(rack, "cableMidView", Q_RETURN_ARG(QVariant, mid), Q_ARG(QVariant, cv));
                    const QPointF scene = rack->mapToScene(mid.toPointF());
                    const QPointF local = mid.toPointF();
                    bool covered = local.y() < 50 || !rack->contains(local);
                    for (auto* m : mods) if (m->contains(m->mapFromScene(scene))) covered = true;
                    if (!covered) { at = scene.toPoint(); break; }
                }
                if (at.x() < 0) QTextStream(stdout) << "cable click: no cable with an uncovered middle in this random rack, skipped\n";
                else
                {
                    const int n0 = ctrl->cables().size();
                    QTest::mouseClick(w, Qt::RightButton, {}, at);
                    QTest::qWait(100);
                    auto* menu = findItem(w->contentItem(), "contextmenu");
                    const bool open = menu->isVisible();
                    QTest::mouseClick(w, Qt::LeftButton, {}, QPoint(5, 5)); // click away closes the menu
                    QTest::qWait(50);
                    QTest::mouseClick(w, Qt::LeftButton, {}, at);
                    QTest::qWait(100);
                    QTextStream(stdout) << "cable click: right-click menu " << open << ", left-click removed it: " << n0 << " -> " << ctrl->cables().size() << "\n";
                }
            }
            app.exit(0);
        });
    for (const QString& a : args)
        if (a.startsWith("--fps="))
        {
            const int seconds = a.mid(6).toInt();
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            struct Stat { QQuickItem* rack = nullptr; int frames = 0, slow = 0; qint64 last = 0; QElapsedTimer clock; };
            auto* st = new Stat;
            st->clock.start();
            if (args.contains("--pan")) st->rack = findItem(w->contentItem(), "rack");   // swing the rack from side to side meanwhile
            QObject::connect(w, &QQuickWindow::frameSwapped, w, [w, st] {
                const qint64 now = st->clock.nsecsElapsed();
                if (st->last && now - st->last > 34'000'000) ++st->slow;
                st->last = now;
                ++st->frames;
                if (st->rack) st->rack->setProperty("panX", 20 + 400 * std::sin(now * 1e-9));
                w->update(); // keep rendering: a frame every vsync, whether or not anything changed
            });
            w->update();
#ifdef _WIN32
            auto cpu = [] { return (double) std::clock() / CLOCKS_PER_SEC; };
#else
            auto cpu = [] { rusage u {}; getrusage(RUSAGE_SELF, &u); return u.ru_utime.tv_sec + u.ru_utime.tv_usec * 1e-6 + u.ru_stime.tv_sec + u.ru_stime.tv_usec * 1e-6; };
#endif
            auto* tick = new QTimer(&app);
            tick->setInterval(1000);
            auto cpu0 = std::make_shared<double>(0);
            auto count = std::make_shared<int>(0);
            QObject::connect(tick, &QTimer::timeout, &app, [&app, st, count, cpu0, cpu, seconds] {
                if (++*count <= 1) { st->frames = 0; st->slow = 0; *cpu0 = cpu(); return; } // the first second is start-up
                QTextStream(stdout) << "FPS " << st->frames << " slow " << st->slow << "\n";
                st->frames = 0;
                st->slow = 0;
                if (*count - 1 >= seconds)
                {
                    QTextStream(stdout) << "CPU " << QString::number((cpu() - *cpu0) / (seconds + 0.0) * 100, 'f', 0) << "% of one core\n";
                    app.exit(0);
                }
            });
            tick->start();
        }
    for (const QString& a : args)
        if (a.startsWith("--shot="))
        {
            const QString file = a.mid(7);
            QTimer::singleShot(args.contains("--play") ? 2600 : 1500, &app, [&engine, &app, file] {
                auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
                const bool ok = w && w->grabWindow().save(file);
                app.exit(ok ? 0 : 1);
            });
        }
    return app.exec();
}
