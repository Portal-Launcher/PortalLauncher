// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace Portal {

class LogUpload;
class Window;

// Portal's own log and crash reports, for the window: the crash the person has not seen yet, the
// reports kept, and the ways to pass them on.
//
// Whatever leaves the PC is prepared first and shown as it will be sent: sign-in tokens, the
// account names of the player and of this PC, email and network addresses are taken out
// (LogScrub::scrub). Copy, share and the saved report all hand on that same text, so what a
// person looked at is exactly what goes. Nothing is ever sent without being asked: there is no
// automatic upload, and the minidumps beside the reports stay on this PC.
class Diagnostics : public QObject {
    Q_OBJECT
    // The newest crash of Portal itself the person has not dismissed, or empty:
    // { id, when (ms), kind, maker, cause, advice, what, module, version, sameVersion }
    Q_PROPERTY(QVariantMap lastCrash READ lastCrash NOTIFY changed)
    // Every report kept, newest first, in the same shape.
    Q_PROPERTY(QVariantList crashes READ crashes NOTIFY changed)
    // The size of Portal's own logs on disk, and how many sessions they cover.
    Q_PROPERTY(double logBytes READ logBytes NOTIFY changed)
    Q_PROPERTY(int logCount READ logCount NOTIFY changed)
    // The service a shared log goes to (Settings, Network), by the name people know it by.
    Q_PROPERTY(QString shareHost READ shareHost CONSTANT)
    Q_PROPERTY(bool sharing READ sharing NOTIFY sharingChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY savingChanged)

   public:
    explicit Diagnostics(QObject* parent);
    static Diagnostics* of(Window* window);

    QVariantMap lastCrash() const { return m_lastCrash; }
    QVariantList crashes() const { return m_crashes; }
    double logBytes() const { return m_logBytes; }
    int logCount() const { return m_logCount; }
    QString shareHost() const;
    bool sharing() const;
    bool saving() const { return m_saving; }

    Q_INVOKABLE void refresh();
    // The crash on Home has been seen; it stays in the list of reports.
    Q_INVOKABLE void dismissCrash();

    // `what` is "log" (this session's log) or a report's id. Prepares on a worker and answers with `prepared`.
    Q_INVOKABLE void prepare(const QString& what);
    // What was prepared, onto the clipboard, or up to the service with the link onto the clipboard.
    Q_INVOKABLE void copy(const QString& what);
    Q_INVOKABLE void share(const QString& what);

    // One zip in Downloads with the logs and reports of the last sessions, prepared the same way. Answers with `saved`.
    Q_INVOKABLE void saveReport();
    // "logs" or "crashes", or a file to show in its folder.
    Q_INVOKABLE void open(const QString& which);
    Q_INVOKABLE void reveal(const QString& path);

   signals:
    void changed();
    void sharingChanged();
    void savingChanged();
    // text: exactly what copy or share hands on; lines: how many; error: why there is nothing.
    void prepared(const QString& what, const QString& text, int lines, const QString& error);
    void shared(const QString& what, const QString& link, const QString& error);
    void copied(const QString& what);
    void saved(const QString& path, const QString& error);

   private:
    QString crashFolder() const;
    QString logFolder() const;

    QVariantMap m_lastCrash;
    QVariantList m_crashes;
    double m_logBytes = 0;
    int m_logCount = 0;
    bool m_saving = false;
    QHash<QString, QString> m_prepared;
    QPointer<LogUpload> m_upload;
    QString m_sharingWhat;
};

}  // namespace Portal
