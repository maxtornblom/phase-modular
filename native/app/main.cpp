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
//   --mixer-test      with --panels=mixer: drag the first fader, switch the first strip off and solo it, check the logic saw it
//   --check   headless (add --audio to play through the sound card): load the patch, play 3 s through the engine, print step/events/level, exit 0 if it ran.
#include "EngineController.h"

#include <juce_events/juce_events.h>

#include <QCoreApplication>
#include <functional>
#include <algorithm>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickItem>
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
            auto* fader = w ? findItem(w->contentItem(), "fader") : nullptr;
            auto* on = w ? findItem(w->contentItem(), "mx-on") : nullptr;
            if (!ctrl || !fader || !on) { QTextStream(stderr) << "no mixer\n"; app.exit(1); return; }
            const QVariantMap t0 = ctrl->mixer()["tracks"].toList().value(0).toMap();
            const QString id = t0["id"].toString();
            auto level = [&] { return ctrl->valuesOf(id)["level"].toDouble(); };
            const double l0 = level();
            const QPoint thumb = fader->mapToScene(QPointF(fader->width() - 14, (1 - fader->property("pos").toDouble()) * (fader->height() - 14) + 7)).toPoint();
            QTest::mousePress(w, Qt::LeftButton, {}, thumb);
            for (int i = 1; i <= 8; ++i) QTest::mouseMove(w, thumb + QPoint(0, i * 8));
            QTest::mouseRelease(w, Qt::LeftButton, {}, thumb + QPoint(0, 64));
            QTest::qWait(150);
            QTextStream(stdout) << "fader dragged down 64 px: level " << l0 << " -> " << level() << "\n";
            QTest::mouseDClick(w, Qt::LeftButton, {}, fader->mapToScene(QPointF(fader->width() / 2, fader->height() / 2)).toPoint());
            QTest::qWait(150);
            QTextStream(stdout) << "double-click resets to 0 dB: level " << level() << "\n";
            QTest::mouseClick(w, Qt::LeftButton, {}, on->mapToScene(QPointF(on->width() / 2, on->height() / 2)).toPoint());
            QTest::qWait(150);
            const bool off = ctrl->mixer()["tracks"].toList().value(0).toMap()["off"].toBool();
            QTextStream(stdout) << "number button switches the strip off: off = " << off << "\n";
            on = findItem(w->contentItem(), "mx-on"); // the strips were rebuilt by the change
            if (on) QTest::mouseClick(w, Qt::LeftButton, {}, on->mapToScene(QPointF(on->width() / 2, on->height() / 2)).toPoint());
            QTest::qWait(150);
            QTextStream(stdout) << "clicked again: off = " << ctrl->mixer()["tracks"].toList().value(0).toMap()["off"].toBool() << "\n";
            {   // pan: click the right end of the first strip that has a pan slider, then double-click to centre
                QString pid;
                for (const QVariant& t : ctrl->mixer()["tracks"].toList()) if (t.toMap()["hasPan"].toBool()) { pid = t.toMap()["id"].toString(); break; }
                if (auto* p = pid.isEmpty() ? nullptr : findItem(w->contentItem(), "mx-pan-" + pid)) {
                    QTest::mouseClick(w, Qt::LeftButton, {}, p->mapToScene(QPointF(p->width() - 2, p->height() / 2)).toPoint());
                    QTest::qWait(150);
                    QTextStream(stdout) << "pan slider clicked at the right end: pan " << ctrl->valuesOf(pid)["pan"].toDouble() << "\n";
                    QTest::mouseDClick(w, Qt::LeftButton, {}, p->mapToScene(QPointF(p->width() / 2, p->height() / 2)).toPoint());
                    QTest::qWait(150);
                    QTextStream(stdout) << "pan double-click centres: pan " << ctrl->valuesOf(pid)["pan"].toDouble() << "\n";
                } else QTextStream(stdout) << "no strip with a pan slider\n";
            }
            {   // multi-solo: Ctrl-click two strips solos both, a plain click then solos just that one
                auto clickSolo = [&](int i, Qt::KeyboardModifiers mod) {
                    const QString tid = ctrl->mixer()["tracks"].toList().value(i).toMap()["id"].toString();
                    if (auto* b = findItem(w->contentItem(), "mx-solo-" + tid)) QTest::mouseClick(w, Qt::LeftButton, mod, b->mapToScene(QPointF(b->width() / 2, b->height() / 2)).toPoint());
                    QTest::qWait(150);
                };
                auto soloed = [&] { QStringList r; for (const QVariant& t : ctrl->mixer()["tracks"].toList()) if (t.toMap()["solo"].toBool()) r << t.toMap()["id"].toString().left(8); return r; };
                clickSolo(0, Qt::ControlModifier);
                clickSolo(1, Qt::ControlModifier);
                QTextStream(stdout) << "ctrl-click solo on two strips: solo count " << soloed().size() << " [" << soloed().join(",") << "]\n";
                clickSolo(1, Qt::NoModifier);
                QTextStream(stdout) << "plain click on one strip: solo count " << soloed().size() << " [" << soloed().join(",") << "]\n";
                clickSolo(1, Qt::NoModifier);
                QTextStream(stdout) << "plain click again clears: solo count " << soloed().size() << "\n";
            }
            app.exit(0);
        });
    if (args.contains("--arrange-test"))
        QTimer::singleShot(1500, &app, [&engine, &app] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            auto* panel = w ? findItem(w->contentItem(), "arrange") : nullptr;
            auto* ctrl = w ? w->findChild<EngineController*>() : nullptr;
            if (!panel || !ctrl) { QTextStream(stderr) << "no arrange panel\n"; app.exit(1); return; }
            const double px = panel->property("px").toDouble(), labelW = panel->property("labelW").toDouble();
            const double top = 44 + 18 + 20 + 2, laneH = 34, gap = 2;
            auto laneY = [&](int i) { return top + i * (laneH + gap) + laneH / 2; };
            auto at = [&](double bar, double y) { return panel->mapToScene(QPointF(labelW + bar * px, y)).toPoint(); };
            auto lanes = [&]() { return ctrl->arrange()["lanes"].toMap(); };
            auto firstTrack = [&]() { return ctrl->arrange()["tracks"].toList().value(0).toMap()["id"].toString(); };
            auto clipsOf = [&](const QString& t) { return lanes()[t].toList(); };
            const QString t0 = firstTrack();
            const QVariantMap c0 = clipsOf(t0).value(0).toMap();
            const int s0 = c0["start"].toInt(), l0 = c0["len"].toInt();
            QTextStream(stdout) << "first clip of " << t0.left(6) << ": bar " << s0 << " len " << l0 << ", clips in lane " << clipsOf(t0).size() << "\n";
            // move it three bars to the right (the lane's next clip is far away in an auto arrangement)
            const double grabBar = s0 + std::min(l0 - 1, 2) + 0.5;
            QTest::mousePress(w, Qt::LeftButton, {}, at(grabBar, laneY(0)));
            for (int i = 1; i <= 6; ++i) QTest::mouseMove(w, at(grabBar + i * 0.5, laneY(0)));
            QTest::mouseRelease(w, Qt::LeftButton, {}, at(grabBar + 3, laneY(0)));
            QTest::qWait(150);
            QTextStream(stdout) << "after dragging 3 bars right: first clip starts at bar " << clipsOf(t0).value(0).toMap()["start"].toInt() << " (was " << s0 << ")\n";
            ctrl->run("phase.actions.undo()");
            QTest::qWait(100);
            QTextStream(stdout) << "after undo: " << clipsOf(t0).value(0).toMap()["start"].toInt() << "\n";
            // select the clip and delete it with the Delete key
            const int n0 = clipsOf(t0).size();
            QTest::mouseClick(w, Qt::LeftButton, {}, at(s0 + 0.5 + std::min(l0 - 1, 1), laneY(0)));
            QTest::keyClick(w, Qt::Key_Delete);
            QTest::qWait(150);
            QTextStream(stdout) << "Delete key: clips in the lane " << n0 << " -> " << clipsOf(t0).size() << "\n";
            ctrl->run("phase.actions.undo()");
            QTest::qWait(100);
            // drag on the ruler to loop bars 2..5
            const double ry = 44 + 9;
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
            QTextStream(stdout) << "draw tool at the end of lane 0: clips " << n1 << " -> " << clipsOf(t0).size() << "\n";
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
            app.exit(0);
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
                if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant()));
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
            app.exit(0);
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
                rack->setProperty("userMoved", true); rack->setProperty("zoom", 1.0);
                rack->setProperty("panX", 40 - mod->x()); rack->setProperty("panY", 60 - mod->y());
                QTest::mouseMove(w, { 5, 5 }); QTest::qWait(220);
                const QPointF at = mod->mapToScene({ 0, 0 });
                const QImage all = w->grabWindow();
                const double r = all.width() / double(w->width());
                all.copy(QRectF(at.x() * r, at.y() * r, mod->width() * r, mod->height() * r).toRect()).scaledToHeight(504, Qt::SmoothTransformation).save(dir + "/" + type + ".jpg", "JPG", 90);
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
                rack->setProperty("userMoved", false); QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant())); QMetaObject::invokeMethod(rack, "clearSelection");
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
                if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant()));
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
            if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant()));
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
            if (auto* rack = findItem(w->contentItem(), "rack")) QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant()));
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
            QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant()));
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
            QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant()));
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
                QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant()));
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
                QMetaObject::invokeMethod(rack, "fit", Q_ARG(QVariant, QVariant()));   // the wheel zoomed in: fit the rack again so the later clicks land on the modules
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
