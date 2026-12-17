// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include "onboarding/Hardware.h"

namespace Portal {

class DiscoverJob;
class OnboardingImport;
class Window;

// The first run of the new window. A new data folder gets the full walk
// through, somebody whose instances are already here gets one short screen,
// and either is shown once: the settings remember which (ShellOnboarding).
// It also opens the import panel alone, as a dialog over the shell.
//
// The choices setup offers are the launcher's own settings (the interface
// writes them through Settings), signing in is Accounts' device code flow, and
// the first instance is made by Library or installed by Discover. What is
// kept here is only which screen is up and how far each of its jobs is.
class Setup : public QObject {
    Q_OBJECT
    // True while the flow covers the shell. finish() clears it; writing false only hides it.
    Q_PROPERTY(bool needed READ needed WRITE setNeeded NOTIFY neededChanged)
    // "fresh", "returning", or "import" for the import panel on its own.
    Q_PROPERTY(QString variant READ variant NOTIFY neededChanged)
    // { instances, accounts, accountName }: what was already here.
    Q_PROPERTY(QVariantMap existing READ existing NOTIFY neededChanged)

    // idle, opening, waiting, done, failed
    Q_PROPERTY(QString signInState READ signInState NOTIFY signInChanged)
    Q_PROPERTY(QString deviceCode READ deviceCode NOTIFY signInChanged)
    Q_PROPERTY(QString verifyUrl READ verifyUrl NOTIFY signInChanged)
    Q_PROPERTY(bool codeCopied READ codeCopied NOTIFY signInChanged)
    Q_PROPERTY(QString signInError READ signInError NOTIFY signInChanged)
    // { name, face } of the account that will play, or null.
    Q_PROPERTY(QVariant account READ account NOTIFY signInChanged)

    // The import panel's backend (launchers, importSelected() and so on).
    Q_PROPERTY(QObject* importer READ importer CONSTANT)

    // { cpu, cores, threads, gpu, vramMb, memoryMb }; empty until the PC has been asked,
    // and a field the system would not give is empty or 0.
    Q_PROPERTY(QVariantMap hardware READ hardware NOTIFY hardwareChanged)
    // The memory setting was changed to suit this PC when setup began.
    Q_PROPERTY(bool memoryAdjusted READ memoryAdjusted NOTIFY hardwareChanged)

    // The newest release, empty until the version list has arrived.
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY latestChanged)
    // The most downloaded modpacks: [{ packId, name, mcVersion, loader, cover, downloads }].
    // packsState is "", loading, ready or error.
    Q_PROPERTY(QString packsState READ packsState NOTIFY packsChanged)
    Q_PROPERTY(QVariantList packs READ packs NOTIFY packsChanged)
    // Mojang's picture for the newest release once it has arrived, a stand-in until then.
    Q_PROPERTY(QUrl vanillaCover READ vanillaCover NOTIFY vanillaCoverChanged)
    // idle, downloading, ready, failed
    Q_PROPERTY(QString firstState READ firstState NOTIFY firstChanged)
    // { name, mcVersion, loader, cover, instanceId, pack }, or null
    Q_PROPERTY(QVariant first READ first NOTIFY firstChanged)
    // 0..1, or -1 while the job cannot say how far it is.
    Q_PROPERTY(double firstProgress READ firstProgress NOTIFY firstProgressChanged)
    Q_PROPERTY(QString firstDetail READ firstDetail NOTIFY firstProgressChanged)
    Q_PROPERTY(QString firstError READ firstError NOTIFY firstChanged)
    // The job on its way can be called off (a pack download can, making an instance cannot).
    Q_PROPERTY(bool firstCancellable READ firstCancellable NOTIFY firstChanged)
    Q_PROPERTY(bool firstPlayed READ firstPlayed NOTIFY firstChanged)

   public:
    explicit Setup(Window* window);
    ~Setup() override;

    bool needed() const { return m_needed; }
    void setNeeded(bool on);
    QString variant() const { return m_variant; }
    QVariantMap existing() const;

    QString signInState() const;
    QString deviceCode() const;
    QString verifyUrl() const;
    bool codeCopied() const { return m_codeCopied; }
    QString signInError() const;
    QVariant account() const;

    QObject* importer() const;

    QVariantMap hardware() const { return m_hardware; }
    bool memoryAdjusted() const { return m_memoryAdjusted; }

    QString latestVersion() const;
    QString packsState() const { return m_packsState; }
    QVariantList packs() const { return m_packs; }
    QUrl vanillaCover() const;
    QString firstState() const { return m_firstState; }
    QVariant first() const;
    double firstProgress() const { return m_firstProgress; }
    QString firstDetail() const { return m_firstDetail; }
    QString firstError() const { return m_firstError; }
    bool firstCancellable() const;
    bool firstPlayed() const { return m_firstPlayed; }

    Q_INVOKABLE void signIn();
    Q_INVOKABLE void cancelSignIn();
    // "Use a different account": the one that is signed in stays, and the next sign-in becomes the default.
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void openVerifyPage();
    Q_INVOKABLE void copyCode();

    // Asks Discover for the popular modpacks. Called when the step that shows them is built.
    Q_INVOKABLE void loadPacks();
    // packId "" makes plain Minecraft at latestVersion.
    Q_INVOKABLE void createFirst(const QString& packId);
    Q_INVOKABLE void cancelFirst();
    Q_INVOKABLE void playFirst();

    // Shows a flow: "fresh", "returning" or "import". Anything else is "fresh".
    Q_INVOKABLE void begin(const QString& kind = QString());
    // Remembers that the flow was seen and lets the shell through. Safe to call from any step.
    Q_INVOKABLE void finish();

   signals:
    void neededChanged();
    void signInChanged();
    void hardwareChanged();
    void latestChanged();
    void vanillaCoverChanged();
    void packsChanged();
    void firstChanged();
    void firstProgressChanged();
    void finished();

   private:
    void wire();
    void startFresh(bool firstTime);
    void readHardware();
    void adjustMemory();
    void adoptPacks();
    void fetchVersionArt();
    void watchJob();
    void setFirst(const QString& state, const QString& error = QString());
    void setFirstProgress(double progress, const QString& detail);

    Window* m_window;
    OnboardingImport* m_importer;

    bool m_needed = false;
    QString m_variant = QStringLiteral("fresh");

    bool m_another = false;
    bool m_codeCopied = false;

    QVariantMap m_hardware;
    bool m_memoryAdjusted = false;
    QFutureWatcher<Onboarding::Hardware> m_hardwareWatcher;

    QString m_packsState;
    QVariantList m_packs;
    QString m_firstState = QStringLiteral("idle");
    QVariantMap m_first;
    double m_firstProgress = -1;
    QString m_firstDetail;
    QString m_firstError;
    bool m_firstPlayed = false;
    // Plain Minecraft is being made by Library, which reports back with `created`.
    bool m_makingVanilla = false;
    QPointer<DiscoverJob> m_job;

    // The picture Mojang shows with the newest release's patch notes, and which version it is for.
    QUrl m_versionArt;
    QString m_versionArtFor;
    bool m_versionArtBusy = false;
};

}  // namespace Portal
