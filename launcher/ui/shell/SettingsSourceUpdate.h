// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>

namespace Portal {

// The update check of a build that has no updater program of its own. Two kinds do:
//  - a build made from source on this PC, where "updating" means running the upgrade
//    script somebody pointed the launcher at, which rebuilds it from the newest release.
//    Only in a build made with the CMake option Launcher_SOURCE_UPDATES, so never in a release;
//  - a Mac release, which has no Sparkle feed yet, where updating means downloading the
//    newest disk image.
// This asks GitHub what the newest release is and says the answer in the settings page;
// nothing here opens a window.
class SourceUpdate : public QObject {
    Q_OBJECT
    // True on a build that updates this way (an upgrade script is set and there, or a Mac release).
    Q_PROPERTY(bool offered READ offered CONSTANT)
    // "script" (rebuild from source), "download" (fetch the new disk image), or empty for a build that has neither
    Q_PROPERTY(QString way READ way CONSTANT)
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
    QString way() const;
    QString state() const { return m_state; }
    QString latest() const { return m_latest; }
    QString running() const;
    QString error() const { return m_error; }

    Q_INVOKABLE void check();
    // On a Mac release: looks by itself a little after the start and every few hours, and says `out` once for each new
    // version. A look that fails says nothing.
    Q_INVOKABLE void watch();
    // Starts the rebuild. Portal closes; the script opens it again when it is done.
    // On a Mac release it opens the download of the new disk image instead.
    Q_INVOKABLE void rebuild();

   signals:
    void changed();
    void out(const QString& version);

   private:
    void set(const QString& state, const QString& latest = QString(), const QString& error = QString());
    void look();

    QString m_state = QStringLiteral("idle");
    QString m_latest;
    QString m_error;
    int m_run = 0;
    bool m_watching = false;
    QString m_told;
};

}  // namespace Portal
