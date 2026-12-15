// Phase 0 prototype of the native Qt UI. Usage: phase_qt_proto [patch.json] [--check]
//   --shot=file.png   render the window after 1.5 s, save it and exit (works with QT_QPA_PLATFORM=offscreen)
//   --play            start playing as soon as the window is up (with --shot: the picture shows the rack playing)
//   --fps=N           measure the frame rate for N seconds (forces a redraw every frame, like the web test's rAF loop),
//                     print per-second fps / slow frames and the process CPU use, then exit. Combine with --play.
//   --logic=bundle.js start from the TypeScript logic bundle (randomise "acid") instead of a patch file
//   --check   headless (add --audio to play through the sound card): load the patch, play 3 s through the engine, print step/events/level, exit 0 if it ran.
#include "EngineController.h"

#include <juce_events/juce_events.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTextStream>
#include <memory>
#include <QElapsedTimer>
#include <sys/resource.h>
#include <QTimer>

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    // JUCE's audio layer expects a message manager; Qt owns the event loop, so this thread is its message thread.
    // JUCE's own queue is not pumped (only device-change notifications use it; a later step can pump it if needed).
    juce::MessageManager::getInstance()->setCurrentThreadAsMessageThread();
    const QStringList args = app.arguments();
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
            app.exit(c.step() > 0 && c.events() > 0 ? 0 : 1);
        });
        return app.exec();
    }

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("PhaseProto", "Main");
    if (args.contains("--play"))
        QTimer::singleShot(300, &app, [&engine] {
            if (auto* c = engine.rootObjects().value(0)->findChild<EngineController*>()) c->play();
        });
    for (const QString& a : args)
        if (a.startsWith("--fps="))
        {
            const int seconds = a.mid(6).toInt();
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
            struct Stat { int frames = 0, slow = 0; qint64 last = 0; QElapsedTimer clock; };
            auto* st = new Stat;
            st->clock.start();
            QObject::connect(w, &QQuickWindow::frameSwapped, w, [w, st] {
                const qint64 now = st->clock.nsecsElapsed();
                if (st->last && now - st->last > 34'000'000) ++st->slow;
                st->last = now;
                ++st->frames;
                w->update(); // keep rendering: a frame every vsync, whether or not anything changed
            });
            w->update();
            auto cpu = [] { rusage u {}; getrusage(RUSAGE_SELF, &u); return u.ru_utime.tv_sec + u.ru_utime.tv_usec * 1e-6 + u.ru_stime.tv_sec + u.ru_stime.tv_usec * 1e-6; };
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
