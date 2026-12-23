// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

namespace Portal {

// One entry in Discover's install queue. The backend owns these and moves them
// along; the page only reads them.
class DiscoverJob : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString jobId READ jobId CONSTANT)
    Q_PROPERTY(QString projectId READ projectId CONSTANT)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QUrl icon READ icon CONSTANT)
    Q_PROPERTY(QString type READ type CONSTANT)
    Q_PROPERTY(QString kind READ kind CONSTANT)
    Q_PROPERTY(QString source READ source CONSTANT)
    Q_PROPERTY(QString instanceId READ instanceId NOTIFY changed)
    Q_PROPERTY(QString instanceName READ instanceName NOTIFY changed)
    Q_PROPERTY(QString versionId READ versionId NOTIFY changed)
    Q_PROPERTY(QString versionNumber READ versionNumber NOTIFY changed)
    Q_PROPERTY(QString fromVersion READ fromVersion NOTIFY changed)
    Q_PROPERTY(QStringList alsoInstalls READ alsoInstalls NOTIFY changed)
    // What it cannot run without and has no build for this instance.
    Q_PROPERTY(QStringList missing READ missing NOTIFY changed)
    Q_PROPERTY(QString phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int attempts READ attempts NOTIFY changed)
    Q_PROPERTY(QVariantList manual READ manual NOTIFY changed)
    Q_PROPERTY(bool resumed READ resumed NOTIFY changed)
    // A run of updates says how each of its files is doing: [{ key, title, from, to, isNew, state,
    // problem, problemText, fix, fixLabel, received, size, fromPool, retryIn, url }]. Other jobs leave it empty.
    Q_PROPERTY(QVariantList files READ files NOTIFY filesChanged)
    // Bytes in so far and in all, how fast they are coming, and the seconds left (-1 when there is no telling).
    Q_PROPERTY(double received READ received NOTIFY filesChanged)
    Q_PROPERTY(double total READ total NOTIFY filesChanged)
    Q_PROPERTY(double speed READ speed NOTIFY filesChanged)
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY filesChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    // "game" while it waits for the instance's game to close before it puts files in place.
    Q_PROPERTY(QString waitingFor READ waitingFor NOTIFY changed)
    Q_PROPERTY(QString note READ note NOTIFY changed)
    Q_PROPERTY(int doneFiles READ doneFiles NOTIFY changed)
    Q_PROPERTY(int failedFiles READ failedFiles NOTIFY changed)

   public:
    explicit DiscoverJob(QObject* parent = nullptr) : QObject(parent) {}

    QString jobId() const { return m_jobId; }
    QString projectId() const { return m_projectId; }
    QString title() const { return m_title; }
    QUrl icon() const { return m_icon; }
    QString type() const { return m_type; }
    QString kind() const { return m_kind; }
    QString source() const { return m_source; }
    QString instanceId() const { return m_instanceId; }
    QString instanceName() const { return m_instanceName; }
    QString versionId() const { return m_versionId; }
    QString versionNumber() const { return m_versionNumber; }
    QString fromVersion() const { return m_fromVersion; }
    QStringList alsoInstalls() const { return m_alsoInstalls; }
    QStringList missing() const { return m_missing; }
    QString phase() const { return m_phase; }
    QString stage() const { return m_stage; }
    double progress() const { return m_progress; }
    QString error() const { return m_error; }
    int attempts() const { return m_attempts; }
    QVariantList manual() const { return m_manual; }
    bool resumed() const { return m_resumed; }
    QVariantList files() const { return m_files; }
    double received() const { return m_received; }
    double total() const { return m_total; }
    double speed() const { return m_speed; }
    int secondsLeft() const { return m_secondsLeft; }
    bool paused() const { return m_paused; }
    QString waitingFor() const { return m_waitingFor; }
    QString note() const { return m_note; }
    int doneFiles() const { return m_doneFiles; }
    int failedFiles() const { return m_failedFiles; }
    // When the player asked for it, or for another try (ms since the epoch).
    qint64 askedAt() const { return m_askedAt; }
    void setAskedNow() { m_askedAt = QDateTime::currentMSecsSinceEpoch(); }
    // Its line in the bell once it is over: the same thing for the same instance has one.
    QString noticeKey() const { return QStringLiteral("install.%1@%2").arg(m_projectId, m_instanceId); }

    void setFiles(const QVariantList& files)
    {
        if (files == m_files)
            return;
        m_files = files;
        emit filesChanged();
    }
    void setBytes(double received, double total)
    {
        if (qFuzzyCompare(m_received + 1, received + 1) && qFuzzyCompare(m_total + 1, total + 1))
            return;
        m_received = received;
        m_total = total;
        emit filesChanged();
    }
    void setSpeed(double speed, int secondsLeft)
    {
        if (qFuzzyCompare(m_speed + 1, speed + 1) && m_secondsLeft == secondsLeft)
            return;
        m_speed = speed;
        m_secondsLeft = secondsLeft;
        emit filesChanged();
    }
    void setPaused(bool paused)
    {
        if (m_paused == paused)
            return;
        m_paused = paused;
        emit changed();
    }
    void setWaitingFor(const QString& what)
    {
        if (m_waitingFor == what)
            return;
        m_waitingFor = what;
        emit changed();
    }
    void setNote(const QString& note)
    {
        if (m_note == note)
            return;
        m_note = note;
        emit changed();
    }
    void setCounts(int done, int failed)
    {
        if (m_doneFiles == done && m_failedFiles == failed)
            return;
        m_doneFiles = done;
        m_failedFiles = failed;
        emit changed();
    }

    void setIdentity(const QString& jobId, const QString& projectId, const QString& title, const QUrl& icon, const QString& type, const QString& kind,
                     const QString& source)
    {
        m_jobId = jobId;
        m_projectId = projectId;
        m_title = title;
        m_icon = icon;
        m_type = type;
        m_kind = kind;
        m_source = source;
    }
    void setInstance(const QString& id, const QString& name)
    {
        m_instanceId = id;
        m_instanceName = name;
        emit changed();
    }
    void setVersion(const QString& id, const QString& number)
    {
        m_versionId = id;
        m_versionNumber = number;
        emit changed();
    }
    void setFromVersion(const QString& version)
    {
        m_fromVersion = version;
        emit changed();
    }
    void setAlsoInstalls(const QStringList& titles)
    {
        m_alsoInstalls = titles;
        emit changed();
    }
    void setMissing(const QStringList& titles)
    {
        m_missing = titles;
        emit changed();
    }
    void setPhase(const QString& phase)
    {
        if (m_phase == phase)
            return;
        m_phase = phase;
        emit phaseChanged();
        emit changed();
    }
    void setStage(const QString& stage)
    {
        if (m_stage == stage)
            return;
        m_stage = stage;
        emit changed();
    }
    void setProgress(double progress)
    {
        progress = qBound(0.0, progress, 1.0);
        if (qFuzzyCompare(m_progress + 1.0, progress + 1.0))
            return;
        m_progress = progress;
        emit changed();
    }
    void setError(const QString& error)
    {
        if (m_error == error)
            return;
        m_error = error;
        emit changed();
    }
    void addAttempt()
    {
        m_attempts++;
        emit changed();
    }
    void setManual(const QVariantList& manual)
    {
        m_manual = manual;
        emit changed();
    }
    void setResumed(bool resumed)
    {
        m_resumed = resumed;
        emit changed();
    }

   signals:
    void changed();
    void phaseChanged();
    void filesChanged();

   private:
    QString m_jobId;
    QString m_projectId;
    QString m_title;
    QUrl m_icon;
    QString m_type;
    QString m_kind = QStringLiteral("install");
    QString m_source;
    QString m_instanceId;
    QString m_instanceName;
    QString m_versionId;
    QString m_versionNumber;
    QString m_fromVersion;
    QStringList m_alsoInstalls;
    QStringList m_missing;
    QString m_phase = QStringLiteral("queued");
    QString m_stage;
    double m_progress = 0;
    QString m_error;
    int m_attempts = 0;
    QVariantList m_manual;
    bool m_resumed = false;
    QVariantList m_files;
    double m_received = 0;
    double m_total = 0;
    double m_speed = 0;
    int m_secondsLeft = -1;
    bool m_paused = false;
    QString m_waitingFor;
    QString m_note;
    int m_doneFiles = 0;
    int m_failedFiles = 0;
    qint64 m_askedAt = QDateTime::currentMSecsSinceEpoch();
};

}  // namespace Portal
