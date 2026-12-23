// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

#include "SelfUpdate.h"

class BaseInstance;

namespace SelfUpdate {

class UpdateSettings;
class EnginePort;

// The launcher's updates, one for the whole process: the shared settings, the flow, and what it
// needs to know about games. It starts with the new window and lives until Portal closes, when a
// staged update is handed to PortalUpdate.exe.
//
// A scripted run (the lab) gets a world of its own: a registry key under
// HKCU\Software\PortalLauncher\Lab, a staging folder in the fixture, the fake releases of
// PORTAL_UPDATE_FEED, and programs that are written down instead of started.
class Service : public QObject {
    Q_OBJECT

   public:
    // Made the first time it is asked for.
    static Service* get();
    // Without making one: null in a run that never showed the new window.
    static Service* existing();

    ~Service() override;

    Flow* flow() const { return m_flow; }
    UpdateSettings* settings() const { return m_settings.get(); }
    bool scripted() const { return m_scripted; }
    bool offered() const;
    bool hasInstaller() const;
    // What the account says about testing Portal, and what a tester follows: "stable" for finished versions only, "beta"
    // for every early one, or "tests:" and the names of the ones they picked, with commas. Both are kept for the next
    // start, which has no account at first.
    void setTester(bool on);
    QString following() const;
    void follow(const QString& what);
    // The page with a release's full notes.
    QString notesUrl(const QString& version) const;
    // Opens the installer to pick another version, or to check every file. False when it could
    // not, or a game is running (`why` says which).
    bool chooseVersion(QString* why = nullptr);
    bool repair(QString* why = nullptr);
    // Whether closing Portal has to ask first, as the window knows it.
    void setCloseWaits(std::function<bool()> waits);
    // What was last asked to start, written down in a scripted run.
    QStringList lastStart() const;

   signals:
    void changed();
    void announce(const QString& what);

   private:
    explicit Service(QObject* parent);
    void watchInstance(BaseInstance* instance);
    void gameMoved();
    bool startInstaller(const QStringList& args);

    bool m_scripted = false;
    std::unique_ptr<UpdateSettings> m_settings;
    EnginePort* m_port = nullptr;
    Flow* m_flow = nullptr;
    // The instances whose game is up, as their signals said.
    QSet<QString> m_playing;
    QSet<const QObject*> m_watched;
    QStringList m_ownStart;
};

}  // namespace SelfUpdate
