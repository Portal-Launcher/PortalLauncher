// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>
#include <stop_token>
#include <utility>

#include "SelfUpdate.h"

namespace PortalSettings {
class UpdateProbe;
}

namespace SelfUpdate {

// Takes away the RUNASINVOKER compatibility layer this process inherited from the program that started it, so
// that nothing Portal starts (Java, a mod's installer) runs under it. Called once, at start.
void forgetInheritedCompatLayer();

// The real world for the flow. With PortalUpdate.exe there, the update engine
// (portal::update, libraries/portal-update) checks and fetches, on a thread of its own, at the
// lowest priority for a fetch nobody waits on. Without it, the old updater program checks, as it
// always did. Every answer comes back on the thread this object lives on.
class EnginePort : public QObject, public Port {
    Q_OBJECT

   public:
    // `helper` (PortalUpdate.exe) decides who checks: the engine while it is there, else `oldUpdater`.
    EnginePort(QString installDir, QString helper, QString oldUpdater, QString dataDir, QObject* parent = nullptr);
    ~EnginePort() override;

    void releases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done) override;
    void stage(const Release& release,
               const QString& staging,
               bool background,
               std::function<void(const Progress&)> progress,
               std::function<void(const QString& error, bool stopped)> done) override;
    void stop() override;
    bool start(const QString& program, const QStringList& args) override;
    bool exists(const QString& path) const override;
    bool complete(const QString& staging) const override;
    void discard(const QString& path) override;
    void quit() override;
    bool closeWaits() const override { return m_closeWaits && m_closeWaits(); }
    // What says so: the window, by the rule its close asks by.
    void setCloseWaits(std::function<bool()> waits) { m_closeWaits = std::move(waits); }
    qint64 now() const override;
    QString startup() const override;
    QString language() const override;
    int applyExit(qint64 launcherPid, const QString& to, qint64 handedAt) const override;
    bool sessionEnding() const override;
    bool installerOpen() const override;
    // Windows asked to end the session (WM_QUERYENDSESSION): for a minute, nothing is handed over.
    void noteSessionEnding();

   protected:
    struct Mailbox;

    // The engine's list, from GitHub (or a feed folder, for the stand-in).
    void engineReleases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done);
    // What the old updater program finds, which is only ever the newest release.
    void oldUpdaterReleases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done);

    QString m_installDir;
    QString m_helper;
    QString m_oldUpdater;
    QString m_dataDir;
    std::shared_ptr<Mailbox> m_mail;
    std::stop_source m_stop;
    std::stop_source m_checkStop;
    qint64 m_endingAt = 0;
    int m_run = 0;
    std::function<bool()> m_closeWaits;
    std::function<void(const Progress&)> m_progress;
    std::function<void(const QString&, bool)> m_done;
    QPointer<PortalSettings::UpdateProbe> m_probe;
};

}  // namespace SelfUpdate
