// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>

namespace Portal {

// The update check of a build made from source on this PC. Such a build has no
// updater program; "updating" means running the upgrade script somebody pointed
// the launcher at, which rebuilds it from the newest release. This asks GitHub
// what the newest release is and says the answer in the settings page; nothing
// here opens a window.
class SourceUpdate : public QObject {
    Q_OBJECT
    // True on a build that updates this way (an upgrade script is set and there).
    Q_PROPERTY(bool offered READ offered CONSTANT)
    // idle, checking, current, available, failed
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // The newest release, once known, and the one that is running.
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    Q_PROPERTY(QString running READ running CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY changed)

   public:
    explicit SourceUpdate(QObject* parent = nullptr);

    // The one that belongs to a window, made the first time it is asked for.
    static SourceUpdate* of(QObject* window);

    bool offered() const;
    QString state() const { return m_state; }
    QString latest() const { return m_latest; }
    QString running() const;
    QString error() const { return m_error; }

    Q_INVOKABLE void check();
    // Starts the rebuild. Portal closes; the script opens it again when it is done.
    Q_INVOKABLE void rebuild();

   signals:
    void changed();

   private:
    void set(const QString& state, const QString& latest = QString(), const QString& error = QString());

    QString m_state = QStringLiteral("idle");
    QString m_latest;
    QString m_error;
    int m_run = 0;
};

}  // namespace Portal
