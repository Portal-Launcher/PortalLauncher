// SPDX-License-Identifier: GPL-3.0-only
#pragma once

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
    Q_PROPERTY(QString phase READ phase NOTIFY phaseChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int attempts READ attempts NOTIFY changed)
    Q_PROPERTY(QVariantList manual READ manual NOTIFY changed)
    Q_PROPERTY(bool resumed READ resumed NOTIFY changed)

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
    QString phase() const { return m_phase; }
    QString stage() const { return m_stage; }
    double progress() const { return m_progress; }
    QString error() const { return m_error; }
    int attempts() const { return m_attempts; }
    QVariantList manual() const { return m_manual; }
    bool resumed() const { return m_resumed; }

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
    QString m_phase = QStringLiteral("queued");
    QString m_stage;
    double m_progress = 0;
    QString m_error;
    int m_attempts = 0;
    QVariantList m_manual;
    bool m_resumed = false;
};

}  // namespace Portal
