// The updater against a made-up release in a temporary folder: no network, no real settings, no real copy of PHASE.
#include "Updater.h"

#include <QDir>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

// (the installer does the work on Windows)
#ifdef _WIN32
#define LINUX_ONLY QSKIP("Linux only");
#else
#define LINUX_ONLY
#endif

namespace
{
const QString kPrefix = "https://github.com/maxtornblom/phase-modular/releases/download/";

QByteArray release(const QString& tag, const QString& name, const QString& url, qint64 size, const QByteArray& digest, const QString& body = "- one")
{
    QJsonObject a { { "name", name }, { "state", "uploaded" }, { "browser_download_url", url }, { "size", (double) size } };
    if (!digest.isNull()) a["digest"] = QString::fromLatin1(digest);
    return QJsonDocument(QJsonObject { { "tag_name", tag }, { "draft", false }, { "prerelease", false }, { "body", body }, { "assets", QJsonArray { a } } }).toJson();
}
void put(const QString& path, const QByteArray& data, bool program = false)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(data);
    f.close();
    if (program) f.setPermissions(f.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser);
}
QByteArray get(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(none)"); }
QMap<QString, QByteArray> tree(const QString& root)
{
    QMap<QString, QByteArray> m;
    QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) { const QString f = it.next(); if (!f.endsWith(".phase-update.lock")) m[QDir(root).relativeFilePath(f)] = get(f); }
    return m;
}
const QByteArray kDigest = "sha256:" + QByteArray(64, 'a');
} // namespace

/** Stands in for the app's Engine. */
class FakeEngine : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool exportBusy MEMBER exportBusy)
public:
    bool exportBusy = false, canSave = true;
    QString saved;
    int released = 0, dropped = 0;
    Q_INVOKABLE void dropUpdate() { saved.clear(); ++dropped; }
    Q_INVOKABLE bool saveForUpdate(const QString& v) { saved = v; return canSave; }
    Q_INVOKABLE void releaseAudio() { ++released; }
};

class UpdaterTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void versions()
    {
        QVERIFY(Updater::isNewer("0.4.10", "0.4.9"));
        QVERIFY(Updater::isNewer("1.0.0", "0.9.9"));
        QVERIFY(!Updater::isNewer("0.4.3", "0.4.3"));
        QVERIFY(!Updater::isNewer("0.4.2", "0.4.3"));
        QVERIFY(!Updater::isNewer("", "0.4.3"));
    }

    void answers()
    {
        const QString n = "phase-linux.tar.gz", url = kPrefix + "v0.5.0/" + n;
        auto r = Updater::parseRelease(release("v0.5.0", n, url, 10, kDigest), n, kPrefix);
        QVERIFY(r.hasAsset && r.verifiable && r.version == "0.5.0" && r.size == 10 && r.sha256.size() == 32);
        QVERIFY(!Updater::parseRelease(release("v0.5.0", "other.zip", url, 10, kDigest), n, kPrefix).hasAsset);
        for (const QString& bad : { QString("https://example.com/v0.5.0/" + n), QString("http://github.com/maxtornblom/phase-modular/releases/download/v0.5.0/" + n),
                                    kPrefix + "v0.4.0/" + n, kPrefix + "../../../other/x/releases/download/v0.5.0/" + n, QString("https://github.com.evil.com/v0.5.0/" + n) })
            QVERIFY2(!Updater::parseRelease(release("v0.5.0", n, bad, 10, kDigest), n, kPrefix).verifiable, qPrintable(bad));
        QVERIFY(!Updater::parseRelease(release("v0.5.0", n, url, 10, {}), n, kPrefix).verifiable);
        QVERIFY(!Updater::parseRelease(release("v0.5.0", n, url, 10, "sha256:zz"), n, kPrefix).verifiable);
        QVERIFY(!Updater::parseRelease(release("v0.5.0", n, url, 0, kDigest), n, kPrefix).verifiable);
        QVERIFY(!Updater::parseRelease(release("v0.5.0", n, url, 9e12, kDigest), n, kPrefix).verifiable);
        for (const char* tag : { "nightly", "v1.2", "v1.2.3/../x", "v1.2.3\n", "" })
            QVERIFY2(!Updater::parseRelease(release(tag, n, url, 10, kDigest), n, kPrefix).error.isEmpty(), tag);
        for (const char* junk : { "", "[]", "{", "<html>", "null" }) QVERIFY(!Updater::parseRelease(junk, n, kPrefix).error.isEmpty());
    }

    void notes()
    {
        const QString s = Updater::plainNotes("Intro\r\n\r\n**Fixed**\r\n- a `b` [c](https://x.y)\r\n\r\n**Install (Linux)**\r\nUnpack");
        QCOMPARE(s, QString::fromUtf8("Intro\n\nFixed\n\u2022 a b c"));
        QCOMPARE(Updater::plainNotes("- A\n- Install updates from PHASE\n- B\n\n## Install\nx"), QString::fromUtf8("\u2022 A\n\u2022 Install updates from PHASE\n\u2022 B"));
        QVERIFY(Updater::plainNotes(QString(90000, 'x')).size() < 4100);
    }

    void kinds()
    {
        LINUX_ONLY
        QTemporaryDir t;
        const QString r = QDir(t.path()).canonicalPath() + "/phase-linux";
        QString root;
        put(r + "/bin/phase", "x", true);
        put(r + "/share/phase/logic.js", "x");
        QCOMPARE(Updater::detectKind(r + "/bin/phase", "1.0.0", &root), Updater::Kind::NotifyOnly);   // (the shape of ~/.local: no marker)
        put(r + "/share/phase/package", "phase-linux 0.9.0\n");
        QCOMPARE(Updater::detectKind(r + "/bin/phase", "1.0.0", &root), Updater::Kind::NotifyOnly);
        put(r + "/share/phase/package", "phase-linux 1.0.0\n");
        QCOMPARE(Updater::detectKind(r + "/bin/phase", "1.0.0", &root), Updater::Kind::LinuxPackage);
        QCOMPARE(root, r);
        QFile::setPermissions(r + "/bin", QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        QCOMPARE(Updater::detectKind(r + "/bin/phase", "1.0.0", &root), Updater::Kind::NotifyOnly);
        QFile::setPermissions(r + "/bin", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }

    void updates_data()
    {
        QTest::addColumn<QString>("what");
        QTest::addColumn<QString>("state");
        for (const char* w : { "good", "spaces" }) QTest::newRow(w) << w << "quit";
        for (const char* w : { "damaged", "short", "long", "missing", "trial fails", "trial other version", "not a program", "link inside", "outside", "wrong marker", "no save", "exporting", "blocked file", "folder may not be written", "own folder may not be written" })
            QTest::newRow(w) << w << "failed";
    }
    void updates()
    {
        LINUX_ONLY
        QFETCH(QString, what);
        QFETCH(QString, state);
        QTemporaryDir t;
        const QString at = t.path() + (what == "spaces" ? QString::fromUtf8("/my \u00f6wn folder") : QString()), root = at + "/phase-linux", pub = at + "/pub/";
        put(root + "/bin/phase", "old program", true);
        put(root + "/share/phase/logic.js", "old logic");
        put(root + "/share/phase/package", "phase-linux 1.0.0\n");
        put(root + "/my song.json", "mine");
        const QString n = at + "/make/phase-linux";
        const QByteArray says = what == "trial other version" ? "PHASE 1.0.0 ok" : "PHASE 1.1.0 ok";
        put(n + "/bin/phase", what == "not a program" ? QByteArray("garbage\x01") : "#!/bin/sh\n[ \"$1\" = --selftest ] && [ -n \"$XDG_CONFIG_HOME\" ] && echo '" + says + "'\nexit " + (what == "trial fails" ? "1" : "0") + "\n", true);
        put(n + "/share/phase/logic.js", "new logic");
        put(n + "/share/phase/package", what == "wrong marker" ? "phase-linux 1.2.0\n" : "phase-linux 1.1.0\n");
        put(n + "/share/new/file", "new file");
        if (what == "link inside") QFile::link("/etc/passwd", n + "/share/phase/link");
        QStringList tar { "-czf", at + "/a.tar.gz", "-C", at + "/make", "phase-linux" };
        if (what == "outside") { put(at + "/evil", "evil"); tar = QStringList { "-czPf", at + "/a.tar.gz", "-C", at + "/make", "phase-linux", "../evil" }; }
        QCOMPARE(QProcess::execute("tar", tar), 0);
        QByteArray data = get(at + "/a.tar.gz");
        const QByteArray digest = "sha256:" + QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
        const qint64 size = data.size();
        if (what == "damaged") data[data.size() / 2] = char(data[data.size() / 2] ^ 1);
        if (what == "short") data.chop(5);
        if (what == "long") data += "more";
        const QString prefix = QString::fromLatin1(QUrl::fromLocalFile(pub).toEncoded()), url = prefix + "v1.1.0/phase-linux.tar.gz";
        if (what != "missing") put(pub + "v1.1.0/phase-linux.tar.gz", data);
        put(at + "/latest.json", release("v1.1.0", "phase-linux.tar.gz", url, size, digest));
        if (what == "blocked file") { QDir().mkpath(root + "/share/new/file/dir"); put(root + "/share/new/file/dir/x", "x"); }   // a folder where a file must go

        bool quit = false;
        QString started;
        Updater::Config c;
        c.api = QUrl::fromLocalFile(at + "/latest.json");
        c.assetPrefix = prefix;
        c.root = root;
        c.work = root + "/.phase-update";
        if (what == "folder may not be written") { put(root + "/share/new/old", "old"); QFile::setPermissions(root + "/share/new", QFileDevice::ReadOwner | QFileDevice::ExeOwner); }
        if (what == "own folder may not be written") QFile::setPermissions(root, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        c.version = "1.0.0";
        c.kind = Updater::Kind::LinuxPackage;
        c.launch = [&](const QString& p, const QStringList&, const QString&) { started = p; return true; };
        c.quit = [&] { quit = true; };
        Updater u(c, nullptr);
        FakeEngine e;
        e.canSave = what != "no save";
        e.exportBusy = what == "exporting";
        u.setProperty("engine", QVariant::fromValue<QObject*>(&e));
        const auto before = tree(root);
        u.check();
        QTRY_COMPARE(u.state(), "available");
        QVERIFY(u.canInstall());
        QCOMPARE(tree(root), before);   // looking changes nothing
        u.install();
        QTRY_VERIFY_WITH_TIMEOUT(quit || u.state() == "failed", 20000);
        QFile::setPermissions(root, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        if (state == "quit")
        {
            QVERIFY2(quit, qPrintable(u.message()));
            QCOMPARE(get(root + "/share/phase/logic.js"), "new logic");
            QCOMPARE(get(root + "/share/new/file"), "new file");
            QCOMPARE(get(root + "/my song.json"), "mine");
            QVERIFY(QFileInfo(root + "/bin/phase").isExecutable() && get(root + "/bin/phase").contains("1.1.0"));
            QCOMPARE(started, root + "/bin/phase");
            QCOMPARE(e.saved, "1.1.0");
            QCOMPARE(e.released, 1);
            QVERIFY(!QFileInfo::exists(c.work));
        }
        else
        {
            QVERIFY(!quit && started.isEmpty() && !u.message().isEmpty());
            QVERIFY(e.saved.isEmpty());   // an old rack must not come back at the next start
            QCOMPARE(e.dropped, what == "blocked file" || what == "folder may not be written" || what == "no save" ? 1 : 0);
            QVERIFY(!u.message().contains("Another PHASE window"));
            QFile::setPermissions(root + "/share/new", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
            auto after = tree(root);
            QCOMPARE(after, before);   // every byte of the old version, and nothing left over
        }
    }

    void cancelling()
    {
        LINUX_ONLY
        QTemporaryDir t;
        const QString root = t.path() + "/phase-linux";
        put(root + "/share/phase/package", "phase-linux 1.0.0\n");
        Updater::Config c;
        c.root = root; c.work = root + "/.phase-update"; c.version = "1.0.0"; c.kind = Updater::Kind::LinuxPackage;
        Updater u(c, nullptr);
        Updater::Release r;
        r.version = "1.1.0"; r.hasAsset = r.verifiable = true; r.size = 100; r.sha256 = QByteArray(32, 'x'); r.url = QUrl::fromLocalFile(t.path() + "/none");
        u.show(r);
        u.install();
        QCOMPARE(u.state(), "downloading");
        u.cancel();
        QCOMPARE(u.state(), "available");
        QTest::qWait(100);
        QCOMPARE(u.state(), "available");
        QVERIFY(!QFileInfo::exists(c.work));
        // and it can start again: the lock is free
        QLockFile l(root + "/.phase-update.lock");
        QVERIFY(l.tryLock(0));
        u.install();
        QCOMPARE(u.state(), "failed");   // (held by somebody else)
        QVERIFY(u.message().contains("Another PHASE window"));
    }

    void cutOff()   // the computer stops between any two files
    {
        LINUX_ONLY
        for (int moved = 0; moved <= 3; ++moved)
        {
            QTemporaryDir t;
            const QString root = t.path() + "/phase-linux", work = root + "/.phase-update", fresh = work + "/new/phase-linux";
            const QStringList files { "share/phase/logic.js", "share/phase/package", "bin/phase" };
            for (const QString& f : files) { put(root + "/" + f, "old " + f.toUtf8(), f == "bin/phase"); put(fresh + "/" + f, "new " + f.toUtf8(), true); put(work + "/backup/" + f, "old " + f.toUtf8(), f == "bin/phase"); }
            put(work + "/swapping", "");
            for (int i = 0; i < moved; ++i) { QFile::remove(root + "/" + files[i]); QVERIFY(QFile::rename(fresh + "/" + files[i], root + "/" + files[i])); }
            QVERIFY(Updater::recoverInterrupted(root));
            for (const QString& f : files) QCOMPARE(get(root + "/" + f), "old " + f.toUtf8());
            QVERIFY(QFileInfo(root + "/bin/phase").isExecutable());
            QVERIFY(!QFileInfo::exists(work));
            QVERIFY(!Updater::recoverInterrupted(root));
        }
    }
    void tryAgainAfterHalf()   // a swap and its way back both failed; "Try again" must not throw the backup away
    {
        LINUX_ONLY
        QTemporaryDir t;
        const QString root = t.path() + "/phase-linux", work = root + "/.phase-update";
        put(root + "/share/phase/package", "phase-linux 1.0.0\n");
        put(root + "/share/phase/logic.js", "new logic");
        put(root + "/bin/phase", "old program", true);
        put(work + "/backup/share/phase/logic.js", "old logic");
        put(work + "/swapping", "");
        Updater::Config c;
        c.root = root; c.work = work; c.version = "1.0.0"; c.kind = Updater::Kind::LinuxPackage;
        Updater u(c, nullptr);
        Updater::Release r;
        r.version = "1.1.0"; r.hasAsset = r.verifiable = true; r.size = 100; r.sha256 = QByteArray(32, 'x'); r.url = QUrl::fromLocalFile(t.path() + "/none");
        u.show(r);
        u.install();
        QTRY_COMPARE(u.state(), "failed");
        QCOMPARE(get(root + "/share/phase/logic.js"), "old logic");
        QVERIFY(!QFileInfo::exists(work));
    }

    void nothingToOffer()
    {
        Updater::Config c;
        c.version = "1.0.0";
        Updater u(c, nullptr);
        Updater::Release r;
        r.version = "1.0.0"; r.hasAsset = true;
        u.show(r);
        QCOMPARE(u.state(), "current");
        r.version = "1.1.0"; r.hasAsset = false;   // (this system's file is not there yet)
        u.show(r);
        QVERIFY(!u.offered());
        r.hasAsset = r.verifiable = true;
        u.show(r);
        QVERIFY(u.offered() && !u.canInstall());   // (a copy that only gets told)
        u.install();
        QCOMPARE(u.state(), "available");
    }

    void neverAsksInTests()
    {
        Updater::Config c;
        c.version = "1.0.0";
        c.api = QUrl("https://example.invalid/");
        Updater u(c, nullptr);
        u.checkAtStart();   // (offscreen)
        QCOMPARE(u.state(), "idle");
        QVERIFY(Updater::mayAsk({ "/x/phase" }, "xcb") && Updater::mayAsk({ "/x/phase", "song.json" }, "windows"));
        for (const char* option : { "--check", "--fresh", "--no-autosave", "--shot=x", "--anything-new" })
            QVERIFY(!Updater::mayAsk({ "/x/phase", "song.json", option }, "xcb"));
        QVERIFY(!Updater::mayAsk({ "/x/phase" }, "offscreen"));
    }
};

QTEST_MAIN(UpdaterTest)
#include "updater_test.moc"
