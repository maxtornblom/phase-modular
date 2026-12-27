#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <qqmlintegration.h>

#include <functional>
#include <memory>

/** Looks for a new release on GitHub and, for the copies that can do it, installs it after a click.
 *  It can replace two kinds of copy: the unpacked Linux package and the one the Windows installer made. Any other copy
 *  (the zip, an own build, a distribution's package) only learns that there is a new version.
 *  Whatever goes wrong, the version that is running stays in place. */
class Updater : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    /** idle, checking, current, available, checkfailed, downloading, testing, installing, failed */
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    /** A newer version is known (also while it installs, and after a failure). */
    Q_PROPERTY(bool offered READ offered NOTIFY changed)
    Q_PROPERTY(bool canInstall READ canInstall NOTIFY changed)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    Q_PROPERTY(QString notes READ notes NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    /** The Engine: saves the rack before the program closes. */
    Q_PROPERTY(QObject* engine MEMBER engine_)

public:
    enum class Kind { NotifyOnly, LinuxPackage, WindowsInstaller };
    struct Config
    {
        QUrl api;            // the latest release, as JSON
        QString assetPrefix; // downloads must come from here
        QString root;        // the folder that is replaced (Linux) or where phase.exe is (Windows)
        QString work;        // downloads and temporary files; removed afterwards
        QString version;
        Kind kind = Kind::NotifyOnly;
        std::function<bool(const QString& program, const QStringList& args, const QString& folder)> launch;
        std::function<void()> quit;
    };
    struct Release
    {
        QString version, notes, error;
        bool hasAsset = false, verifiable = false;
        QUrl url;
        qint64 size = 0;
        QByteArray sha256;
    };

    explicit Updater(QObject* parent = nullptr);          // this copy, the real releases
    Updater(Config config, QObject* parent);              // (tests)
    ~Updater() override;

    Q_INVOKABLE void check();
    /** At start: only for a normal start by a person. Any --option (tests, pictures, renders) or a run without a screen never asks. */
    Q_INVOKABLE void checkAtStart();
    Q_INVOKABLE void install();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openReleasePage() const;
    /** (--topbar-test) shows this release as if GitHub had answered it */
    void show(const Release& r);

    QString state() const { return state_; }
    bool busy() const { return state_ == "downloading" || state_ == "testing" || state_ == "installing"; }
    bool offered() const { return !release_.version.isEmpty(); }
    bool canInstall() const { return offered() && config_.kind != Kind::NotifyOnly && release_.verifiable; }
    QString version() const { return config_.version; }
    QString latest() const { return release_.version; }
    QString notes() const { return release_.notes; }
    QString message() const { return message_; }
    double progress() const { return progress_; }

    /** A normal start by a person: no --option, and a screen. */
    static bool mayAsk(const QStringList& args, const QString& platform);
    static bool isNewer(const QString& version, const QString& than);
    static Release parseRelease(const QByteArray& json, const QString& assetName, const QString& assetPrefix);
    static QString plainNotes(const QString& markdown);
    /** Which kind of copy the program at `exe` is; `root` gets its folder. */
    static Kind detectKind(const QString& exe, const QString& version, QString* root);
    /** Puts the files of `from` over those in `root`; keeps the old ones in work/backup. Returns what went wrong; then `root` is as it was. */
    static QString swapIn(const QString& from, const QString& root, const QString& work);
    /** An update that was cut off half way (a crash, a power cut): the old files go back. True when they did, and PHASE must start again. */
    static bool recoverInterrupted(const QString& root);
    /** Before the window opens: recovers, and tells an installer that PHASE is open. True: a fresh copy was started, leave. */
    static bool atStart();

signals:
    void changed();
    void progressChanged();

private:
    void setState(const QString& state, const QString& message = {});
    void fail(const QString& message);
    void downloaded();
    void unpackAndTest();
    void swapAndRestart();
    void runInstaller();
    bool saveWork();
    bool saved_ = false;   // the rack waits for the first start of the new version

    Config config_;
    QObject* engine_ = nullptr;
    QNetworkAccessManager net_;
    QPointer<QNetworkReply> reply_;
    QString state_ = "idle", message_;
    Release release_;
    double progress_ = 0;
    QFile file_;
    QCryptographicHash hash_ { QCryptographicHash::Sha256 };
    std::unique_ptr<QLockFile> lock_;
    std::unique_ptr<QProcess> trial_;
    QTimer trialLimit_;
};
