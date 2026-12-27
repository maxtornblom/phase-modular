#include "Updater.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QVersionNumber>

#include <algorithm>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cstdio>
#include <unistd.h>
#endif

namespace
{
const char* const kApi = "https://api.github.com/repos/maxtornblom/phase-modular/releases/latest";
const char* const kAssets = "https://github.com/maxtornblom/phase-modular/releases/download/";
const char* const kPage = "https://github.com/maxtornblom/phase-modular/releases/latest";
const char* const kMarker = "share/phase/package";
constexpr qint64 kMaxReply = 1 << 20, kMaxAsset = 500ll << 20;

QString markerText(const QString& version) { return "phase-linux " + version; }

QString readMarker(const QString& root)
{
    QFile f(root + "/" + kMarker);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(200)).trimmed() : QString();
}

/** Every file below `root`, relative to it; the program itself last. */
QStringList filesOf(const QString& root)
{
    QStringList files;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) files << QDir(root).relativeFilePath(it.next());
    files.sort();
    if (files.removeAll("bin/phase")) files << "bin/phase";
    return files;
}

/** Replaces `to` in one step, so there is a whole file there at any moment. */
bool moveOver(const QString& from, const QString& to)
{
#ifdef _WIN32
    return MoveFileExW((LPCWSTR) QDir::toNativeSeparators(from).utf16(), (LPCWSTR) QDir::toNativeSeparators(to).utf16(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return std::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0;
#endif
}

void flushDisk()
{
#ifndef _WIN32
    ::sync();
#endif
}

bool sameFile(const QString& a, const QString& b)
{
    QFile x(a), y(b);
    return x.open(QIODevice::ReadOnly) && y.open(QIODevice::ReadOnly) && x.size() == y.size() && x.readAll() == y.readAll();
}

/** Copies the kept files back over the new ones (those that were not replaced yet stay as they are). */
bool putBack(const QString& root, const QString& work)
{
    const QString backup = work + "/backup";
    bool ok = true;
    for (const QString& f : filesOf(backup))
    {
        if (sameFile(backup + "/" + f, root + "/" + f)) continue;
        const QString tmp = work + "/back.tmp";
        QFile::remove(tmp);
        ok = QFile::copy(backup + "/" + f, tmp) && moveOver(tmp, root + "/" + f) && ok;
    }
    flushDisk();
    return ok;
}

#ifdef _WIN32
HANDLE runningMutex = nullptr;
bool mutexExists(const wchar_t* name)
{
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (h) CloseHandle(h);
    return h != nullptr;
}
#endif
} // namespace

// ---- which copy this is ----

Updater::Kind Updater::detectKind(const QString& exe, const QString& version, QString* root)
{
    const QFileInfo program(exe);
    const QString folder = program.canonicalPath();
#ifdef _WIN32
    *root = folder;
    if (!QFileInfo::exists(folder + "/unins000.exe")) return Kind::NotifyOnly;
    // (the installer's own entry must be about this very folder: a copied folder is not an installed one)
    const QSettings entry("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{6E0C5B52-3B0E-4C0B-9A55-7D1B0F2C8A41}_is1", QSettings::NativeFormat);
    const QString at = QFileInfo(QDir::fromNativeSeparators(entry.value("InstallLocation").toString())).canonicalFilePath();
    Q_UNUSED(version)
    return !at.isEmpty() && at.compare(folder, Qt::CaseInsensitive) == 0 ? Kind::WindowsInstaller : Kind::NotifyOnly;
#else
    const QDir up(folder + "/..");
    *root = up.canonicalPath();
    if (program.fileName() != "phase" || QFileInfo(folder).fileName() != "bin" || readMarker(*root) != markerText(version)) return Kind::NotifyOnly;
    if (geteuid() == 0 || qEnvironmentVariableIsSet("APPIMAGE")) return Kind::NotifyOnly;
    for (const char* system : { "/usr/", "/opt/", "/nix/", "/snap/", "/app/" }) if ((*root + "/").startsWith(system)) return Kind::NotifyOnly;
    for (const char* dir : { "", "/bin", "/share", "/share/phase" })
        if (!QFileInfo(*root + dir).isWritable()) return Kind::NotifyOnly;
    return Kind::LinuxPackage;
#endif
}

Updater::Updater(QObject* parent) : Updater([] {
    Config c;
    c.api = QUrl(kApi);
    c.assetPrefix = kAssets;
    c.version = QCoreApplication::applicationVersion();
    c.kind = detectKind(QCoreApplication::applicationFilePath(), c.version, &c.root);
    c.work = c.kind == Kind::LinuxPackage ? c.root + "/.phase-update" : QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/update";
    c.launch = [](const QString& program, const QStringList& args, const QString& folder) { return QProcess::startDetached(program, args, folder); };
    c.quit = [] { QCoreApplication::quit(); };
    return c;
}(), parent) {}

Updater::Updater(Config config, QObject* parent) : QObject(parent), config_(std::move(config))
{
    trialLimit_.setSingleShot(true);
    trialLimit_.setInterval(30000);
    connect(&trialLimit_, &QTimer::timeout, this, [this] { if (trial_) trial_->kill(); });
}

Updater::~Updater()
{
    if (reply_) { reply_->disconnect(this); reply_->abort(); }
    if (trial_) { trial_->disconnect(this); trial_->kill(); trial_->waitForFinished(2000); }
}

void Updater::setState(const QString& state, const QString& message)
{
    // no new version after all: the rack kept for it must not replace later work at the next start
    if (state == "failed" && saved_ && engine_) QMetaObject::invokeMethod(engine_, "dropUpdate");
    if (state == "failed") saved_ = false;
    state_ = state;
    message_ = message;
    emit changed();
}

void Updater::fail(const QString& message)
{
    file_.close();
    if (lock_ || config_.kind == Kind::WindowsInstaller) QDir(config_.work).removeRecursively();
    lock_.reset();
    setState("failed", message);
}

// ---- is there a new version ----

bool Updater::isNewer(const QString& version, const QString& than)
{
    return QVersionNumber::compare(QVersionNumber::fromString(version), QVersionNumber::fromString(than)) > 0;
}

QString Updater::plainNotes(const QString& markdown)
{
    static const QRegularExpression link(R"(\[([^\]]*)\]\([^)]*\))"), bullet(R"(^\s*[-*] )", QRegularExpression::MultilineOption),
        heading(R"(^#+ *)", QRegularExpression::MultilineOption), install(R"(^(\*\*|#+ *)Install\b.*)", QRegularExpression::MultilineOption | QRegularExpression::DotMatchesEverythingOption);
    QString s = markdown;
    s.remove('\r').remove(install);   // (how to install it is of no use here)
    s.replace(link, "\\1").replace(bullet, QString::fromUtf8("\u2022 ")).remove(heading).remove("**").remove('`');
    s = s.trimmed();
    return s.size() > 4000 ? s.left(4000).trimmed() + QString::fromUtf8("\u2026") : s;
}

Updater::Release Updater::parseRelease(const QByteArray& json, const QString& assetName, const QString& assetPrefix)
{
    static const QRegularExpression tag(R"(\Av?(\d{1,4}\.\d{1,4}\.\d{1,4})\z)"), digest(R"(\Asha256:([0-9a-f]{64})\z)");
    Release r;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const auto m = tag.match(o["tag_name"].toString());
    if (!m.hasMatch()) { r.error = "GitHub gave an answer PHASE does not understand."; return r; }
    if (o["draft"].toBool() || o["prerelease"].toBool()) return r;
    r.version = m.captured(1);
    r.notes = plainNotes(o["body"].toString());
    for (const QJsonValue& v : o["assets"].toArray())
    {
        const QJsonObject a = v.toObject();
        if (a["name"].toString() != assetName || (a.contains("state") && a["state"].toString() != "uploaded")) continue;
        r.hasAsset = true;
        r.url = QUrl(a["browser_download_url"].toString(), QUrl::StrictMode);
        r.size = (qint64) a["size"].toDouble();
        const auto d = digest.match(a["digest"].toString());
        if (d.hasMatch()) r.sha256 = QByteArray::fromHex(d.captured(1).toLatin1());
        // (the exact release's own file: no "..", no other project)
        r.verifiable = d.hasMatch() && r.size > 0 && r.size <= kMaxAsset && r.url.isValid() && r.url.toEncoded() == QUrl(assetPrefix + "v" + r.version + "/" + assetName).toEncoded();
    }
    return r;
}

void Updater::show(const Release& r)
{
    release_ = {};
    if (!r.error.isEmpty()) return setState("checkfailed", r.error);
    // (the files for one system can come later than the release: until then there is nothing to offer here)
    if (!isNewer(r.version, config_.version) || !r.hasAsset) return setState("current");
    release_ = r;
    setState("available");
}

bool Updater::mayAsk(const QStringList& args, const QString& platform)
{
    return platform != "offscreen" && platform != "minimal" && std::none_of(args.begin(), args.end(), [](const QString& a) { return a.startsWith("--"); });
}

void Updater::checkAtStart()
{
    if (state_ != "idle") return;   // (somebody was quicker with "Look now", or an update is on its way)
    if (!mayAsk(QCoreApplication::arguments(), QGuiApplication::platformName())) return;
    // an update that did not get through says so once
    QSettings s;
    const QString target = s.value("update/target").toString();
    s.remove("update/target");
    if (!target.isEmpty() && isNewer(target, config_.version))
        return setState("failed", "The update to " + target + " did not finish. You still have PHASE " + config_.version + ", and your work is as you left it.");
    if (config_.kind != Kind::LinuxPackage) QDir(config_.work).removeRecursively();   // the installer that brought us here
    if (engine_ && !engine_->property("settings").toMap().value("checkUpdates", true).toBool()) return;
    check();
}

void Updater::check()
{
    if (busy() || state_ == "checking") return;
    setState("checking");
    QNetworkRequest q(config_.api);
    q.setTransferTimeout(15000);
    q.setRawHeader("User-Agent", "PHASE");          // nothing about the person, the computer or the music
    q.setRawHeader("Accept-Language", "en");        // (Qt would send the system's language)
    q.setRawHeader("Accept", "application/vnd.github+json");
    reply_ = net_.get(q);
    QNetworkReply* reply = reply_;
    connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 got, qint64) { if (got > kMaxReply) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return setState("checkfailed", "Could not reach GitHub.");
        const char* asset = config_.kind == Kind::WindowsInstaller ? "PHASE-Setup.exe" :
#ifdef _WIN32
            "phase-windows.zip";
#else
            "phase-linux.tar.gz";
#endif
        show(parseRelease(reply->read(kMaxReply), asset, config_.assetPrefix));
    });
}

void Updater::openReleasePage() const { QDesktopServices::openUrl(QUrl(kPage)); }

// ---- getting it ----

void Updater::install()
{
    if (busy() || !canInstall()) return;
    if (engine_ && engine_->property("exportBusy").toBool()) return setState("failed", "An export is running. Try again when it is done.");
    if (config_.kind == Kind::LinuxPackage)
    {
        auto lock = std::make_unique<QLockFile>(config_.root + "/.phase-update.lock");
        lock->setStaleLockTime(0);
        if (!lock->tryLock(0))
            return setState("failed", lock->error() == QLockFile::LockFailedError ? "Another PHASE window is updating already." : "PHASE may not write to its own folder, " + config_.root + ".");
        if (QFileInfo::exists(config_.work + "/swapping"))   // an earlier try stopped half way: its backup is the only whole copy
        {
            if (!putBack(config_.root, config_.work)) return setState("failed", "The old version could not be put back yet. Close PHASE and start it again.");
            QFile::remove(config_.work + "/swapping");
        }
        if (readMarker(config_.root) != markerText(config_.version)) return setState("failed", "PHASE was updated already. Close it and start it again.");
        lock_ = std::move(lock);
    }
    QDir(config_.work).removeRecursively();
    if (!QDir().mkpath(config_.work)) return fail("There is no room to download to: " + config_.work + " cannot be made.");
    const QStorageInfo disk(config_.work);
    if (disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < release_.size * 8 + (50ll << 20)) return fail("There is not enough free space on the disk.");
    file_.setFileName(config_.work + (config_.kind == Kind::WindowsInstaller ? "/PHASE-Setup.exe" : "/phase-linux.tar.gz"));
    if (!file_.open(QIODevice::WriteOnly | QIODevice::Truncate)) return fail("The download could not be saved: " + file_.errorString());
    hash_.reset();
    progress_ = 0;
    emit progressChanged();
    setState("downloading");

    QNetworkRequest q(release_.url);
    q.setTransferTimeout(30000);   // (without a single byte)
    q.setRawHeader("User-Agent", "PHASE");
    q.setRawHeader("Accept-Language", "en");
    reply_ = net_.get(q);
    QNetworkReply* reply = reply_;
    auto take = [this, reply] {   // false: stopped
        const QByteArray data = reply->readAll();
        if (file_.pos() + data.size() > release_.size || file_.write(data) != data.size()) return false;
        hash_.addData(data);
        progress_ = double(file_.pos()) / double(release_.size);
        emit progressChanged();
        return true;
    };
    connect(reply, &QNetworkReply::readyRead, this, [reply, take] { if (!take()) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, take] {
        reply->deleteLater();
        if (state_ != "downloading") return;   // cancelled
        if (file_.error() != QFileDevice::NoError) return fail("The download could not be saved: " + file_.errorString() + ". Nothing was changed.");
        if (reply->error() != QNetworkReply::NoError) return fail("The download stopped. Nothing was changed.");
        if (!take() || !file_.flush()) return fail("The download could not be saved. Nothing was changed.");
        downloaded();
    });
}

void Updater::cancel()
{
    if (state_ != "downloading") return;
    setState("available");
    if (reply_) reply_->abort();
    file_.close();
    QDir(config_.work).removeRecursively();
    lock_.reset();
}

void Updater::downloaded()
{
    const qint64 size = file_.pos();
    file_.close();
    if (size != release_.size || hash_.result() != release_.sha256) return fail("The download was damaged. Nothing was changed.");
    if (config_.kind == Kind::WindowsInstaller) runInstaller();
    else unpackAndTest();
}

bool Updater::saveWork()
{
    if (!engine_) return true;
    bool ok = false;
    saved_ = true;
    return QMetaObject::invokeMethod(engine_, "saveForUpdate", Q_RETURN_ARG(bool, ok), Q_ARG(QString, release_.version)) && ok;
}

// ---- Linux: unpack, try the new program, change the files over, start it ----

void Updater::unpackAndTest()
{
    setState("testing");
    const QString archive = file_.fileName(), fresh = config_.work + "/new", root = fresh + "/phase-linux";
    auto tar = [&](const QStringList& args, QByteArray* out) {
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("LC_ALL", "C");
        env.remove("TAR_OPTIONS");
        p.setProcessEnvironment(env);
        p.start("tar", args);
        if (!p.waitForFinished(60000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) { p.kill(); p.waitForFinished(1000); return false; }
        if (out) *out = p.readAllStandardOutput();
        return true;
    };
    const QString bad = "The download could not be unpacked. Nothing was changed.";
    QByteArray names, list;
    if (!tar({ "-tzf", archive }, &names) || !tar({ "-tvzf", archive }, &list)) return fail(bad);
    for (const QByteArray& line : names.split('\n'))
        if (!line.isEmpty() && (!(line == "phase-linux" || line.startsWith("phase-linux/")) || line.split('/').contains(".."))) return fail(bad);
    for (const QByteArray& line : list.split('\n'))
        if (!line.isEmpty() && line[0] != '-' && line[0] != 'd') return fail(bad);   // (no links, no devices)
    if (!QDir().mkpath(fresh) || !tar({ "-xzf", archive, "-C", fresh, "--no-same-owner" }, nullptr)) return fail(bad);
    if (!QFileInfo(root + "/bin/phase").isExecutable() || !QFileInfo(root + "/share/phase/logic.js").isFile() || readMarker(root) != markerText(release_.version)) return fail(bad);

    // the new program must start here: it can need a newer Qt than this computer has
    trial_ = std::make_unique<QProcess>();
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char* x : { "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME" }) env.insert(x, config_.work + "/trial");   // never the real settings
    trial_->setProcessEnvironment(env);
    trial_->setWorkingDirectory(config_.work);
    auto done = [this](bool ok) {
        if (state_ != "testing") return;
        trialLimit_.stop();
        trial_.release()->deleteLater();
        if (ok) swapAndRestart();
        else fail("PHASE " + release_.version + " does not start on this computer. It may need a newer Qt. Nothing was changed.");
    };
    connect(trial_.get(), &QProcess::finished, this, [this, done](int code, QProcess::ExitStatus how) {
        done(how == QProcess::NormalExit && code == 0 && trial_->readAllStandardOutput().contains(("PHASE " + release_.version + " ok").toUtf8()));
    });
    connect(trial_.get(), &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) done(false); });
    trialLimit_.start();
    trial_->start(root + "/bin/phase", { "--selftest" });
}

QString Updater::swapIn(const QString& from, const QString& root, const QString& work)
{
    const QString backup = work + "/backup", journal = work + "/swapping";
    QDir(backup).removeRecursively();
    const QStringList files = filesOf(from);
    for (const QString& f : files)
    {
        const QFileInfo old(root + "/" + f), kept(backup + "/" + f);
        if (!QDir().mkpath(old.path()) || !QDir().mkpath(kept.path())) return "a folder could not be made";
        if (!QFileInfo(old.path()).isWritable() || old.isDir()) return "PHASE may not write to " + old.path();
        if (old.exists() && !QFile::copy(old.filePath(), kept.filePath())) return "the old version could not be kept";
    }
    flushDisk();
    QFile j(journal);
    if (!j.open(QIODevice::WriteOnly)) return "the disk could not be written";
    j.close();
    flushDisk();
    for (const QString& f : files)
        if (!moveOver(from + "/" + f, root + "/" + f))
        {
            if (putBack(root, work)) QFile::remove(journal);   // (else the next start tries again)
            return "a file could not be replaced";
        }
    flushDisk();
    QFile::remove(journal);
    return {};
}

void Updater::swapAndRestart()
{
    setState("installing");
    if (!saveWork()) return fail("Your work could not be saved first, so nothing was changed.");
    const QString error = swapIn(config_.work + "/new/phase-linux", config_.root, config_.work);
    if (!error.isEmpty())
    {
        if (QFileInfo::exists(config_.work + "/swapping"))   // keep the backup: the next start puts it back
        {
            lock_.reset();
            return setState("failed", "The update did not work: " + error + ". Close PHASE and start it again to get the old version back.");
        }
        return fail("The update did not work: " + error + ". You still have PHASE " + config_.version + ".");
    }
    if (engine_) QMetaObject::invokeMethod(engine_, "releaseAudio");
    lock_->unlock();
    QDir(config_.work).removeRecursively();
    if (!config_.launch(config_.root + "/bin/phase", {}, QDir::homePath()))
    {
        lock_.reset();
        return setState("failed", "PHASE " + release_.version + " is installed. Close this window and start PHASE again.");
    }
    config_.quit();
}

bool Updater::recoverInterrupted(const QString& root)
{
    const QString work = root + "/.phase-update";
    if (!QFileInfo::exists(work + "/swapping")) return false;
    QLockFile lock(root + "/.phase-update.lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0) || !putBack(root, work) || !QFile::remove(work + "/swapping")) return false;
    QDir(work).removeRecursively();
    return true;
}

// ---- Windows: the installer does it ----

void Updater::runInstaller()
{
#ifdef _WIN32
    setState("installing");
    // other PHASE windows would be closed without a question
    if (runningMutex) { CloseHandle(runningMutex); runningMutex = nullptr; }
    const bool others = mutexExists(L"PHASE-running");
    runningMutex = CreateMutexW(nullptr, FALSE, L"PHASE-running");
    if (others) return fail("Close the other PHASE windows first, then try again.");
    if (!saveWork()) return fail("Your work could not be saved first, so nothing was changed.");
    {   // what is started is what was checked
        QFile f(file_.fileName());
        QCryptographicHash again(QCryptographicHash::Sha256);
        if (!f.open(QIODevice::ReadOnly) || !again.addData(&f) || again.result() != release_.sha256) return fail("The download was changed or removed on this computer. Nothing was changed.");
    }
    if (!config_.launch(file_.fileName(), { "/SILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/relaunch=" + QDir::toNativeSeparators(config_.root) }, config_.work))
        return fail("The installer did not start. Nothing was changed.");
    auto* wait = new QTimer(this);   // leave when the installer is there; it waits for us
    auto left = std::make_shared<int>(360);   // (a minute and a half: a virus scanner may look at it first)
    connect(wait, &QTimer::timeout, this, [this, wait, left] {
        if (mutexExists(L"PHASE-setup-ready")) { wait->stop(); saveWork(); config_.quit(); }   // (once more: the keys still worked while we waited)
        else if (--*left <= 0) { wait->deleteLater(); setState("failed", "The installer did not start. Windows or a virus scanner may have stopped it. Nothing was changed."); }
    });
    wait->start(250);
#endif
}

bool Updater::atStart()
{
#ifdef _WIN32
    // started by hand while an update is being installed: out of the way, the installer opens PHASE when it is done (and says so with PHASE_UPDATED)
    if (mutexExists(L"PHASE-setup-ready") && !qEnvironmentVariableIsSet("PHASE_UPDATED")) return true;
    runningMutex = CreateMutexW(nullptr, FALSE, L"PHASE-running");
    return false;
#else
    const QString program = QCoreApplication::applicationFilePath();
    const QString root = QDir(QFileInfo(program).canonicalPath() + "/..").canonicalPath();
    if (root.isEmpty() || !recoverInterrupted(root)) return false;
    return QProcess::startDetached(root + "/bin/phase", QCoreApplication::arguments().mid(1));
#endif
}
