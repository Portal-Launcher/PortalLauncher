// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QVariantList>

#include <functional>

class Task;

namespace Portal {

class Discover;
class DiscoverJob;
class JavaGet;

// Every long job the window has started, in one list: what it is, how far along,
// and what can be done about it. The top bar's Activity button shows it, and
// closing the window asks about whatever on it is not finished.
//
// A job is queued, running, failed or done. Done ones leave by themselves after
// a few seconds; failed ones stay until they are retried or dismissed.
class Activity : public QAbstractListModel {
    Q_OBJECT
    // Queued and running together: what closing the window would cut off.
    Q_PROPERTY(int busy READ busy NOTIFY countsChanged)
    Q_PROPERTY(int failed READ failed NOTIFY countsChanged)
    Q_PROPERTY(int count READ count NOTIFY countsChanged)
    // Set by the window right before it closes for good, so the close is not asked about twice.
    Q_PROPERTY(bool leaving READ leaving WRITE setLeaving NOTIFY leavingChanged)
    // Stop them and quit was asked for and some are still finishing.
    Q_PROPERTY(bool stopping READ stopping NOTIFY stoppingChanged)

   public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        KindRole,
        TitleRole,
        DetailRole,
        ProgressRole,
        StateRole,
        CanCancelRole,
        CanRetryRole,
        CanOpenRole,
        InstanceIdRole,
    };

    // What the job's owner does when asked. A job without cancel cannot be stopped and is waited for.
    struct Hooks {
        std::function<void()> cancel;
        std::function<void()> retry;
        std::function<void()> dismiss;
        // Instead of retry where the job may not be able to start: says why it cannot, or nothing once it runs again.
        std::function<QString()> again = {};
    };

    explicit Activity(QObject* parent = nullptr);
    ~Activity() override;

    // The window's ledger, or none between windows.
    static Activity* current();

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int busy() const;
    int failed() const;
    int count() const { return static_cast<int>(m_jobs.size()); }
    bool leaving() const { return m_leaving; }
    void setLeaving(bool leaving);
    bool stopping() const { return m_stopping; }

    // A job of the caller's own: it says how it goes with the calls below.
    QString add(const QString& kind, const QString& title, const QString& instanceId, Hooks hooks, const QString& state = QStringLiteral("running"));
    void setDetail(const QString& id, const QString& detail);
    // Between 0 and 1, or below 0 when there is no telling.
    void setProgress(const QString& id, double progress);
    void setState(const QString& id, const QString& state);
    void succeed(const QString& id, const QString& detail = {});
    void fail(const QString& id, const QString& reason);
    // Gone from the list: stopped, or taken over by something that shows it better.
    void drop(const QString& id);

    // A launcher task, followed through its own signals. Stopping it aborts it unless hooks say otherwise.
    QString track(Task* task, const QString& kind, const QString& title, const QString& instanceId = {}, Hooks hooks = {});

    // Discover keeps its own queue; the ledger shows it as it goes.
    void watchDiscover(Discover* discover);
    // A Java download from the settings page.
    void watchJava(JavaGet* java);

    Q_INVOKABLE void cancel(const QString& id);
    Q_INVOKABLE void retry(const QString& id);
    Q_INVOKABLE void dismiss(const QString& id);
    // Asks every job that can stop to stop. The rest are waited for; busy reaching 0 says when it is over.
    Q_INVOKABLE void stopAll();
    // What is still going, by name, for the question asked before closing.
    Q_INVOKABLE QStringList busyTitles() const;
    // The whole list as plain values, for a scripted run.
    Q_INVOKABLE QVariantList snapshot() const;

   signals:
    void countsChanged();
    void leavingChanged();
    void stoppingChanged();

   private:
    struct Job {
        QString id;
        QString kind;
        QString title;
        QString detail;
        double progress = -1;
        QString state;
        QString instanceId;
        Hooks hooks;
    };

    int rowOf(const QString& id) const;
    void changedAt(int row);
    void countsMayHaveChanged();
    void syncDiscover();
    void syncJava();
    static bool isBusy(const QString& state) { return state == QLatin1String("queued") || state == QLatin1String("running"); }

    QList<Job> m_jobs;
    int m_serial = 0;
    int m_lastBusy = 0;
    int m_lastFailed = 0;
    int m_lastCount = 0;
    bool m_leaving = false;
    bool m_stopping = false;

    QPointer<Discover> m_discover;
    // Discover's job ids against the ledger's, and the finished ones already shown once.
    QHash<QString, QString> m_fromDiscover;
    QSet<QString> m_discoverShown;

    QPointer<JavaGet> m_java;
    QString m_javaJob;

    static Activity* s_current;
};

}  // namespace Portal
