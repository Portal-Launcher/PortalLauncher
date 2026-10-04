// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "portalsettings/UpdateProbe.h"

class QQmlEngine;
class QEvent;
class Setting;

namespace Portal {

class App;
class Library;

// The launcher's global settings as the settings page sees them. Each property
// reads and writes one stored value (or a few), writing saves it and applies it
// at once, and `changed` says something moved. Values that an instance can
// override are the defaults every instance starts from.
//
// A few properties have no setting behind them in the launcher (the page hides
// their rows, see `has`). They keep their value for the run only.
class Settings : public QObject {
    Q_OBJECT

    // General
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY changed)
    Q_PROPERTY(QString updateChannel READ updateChannel WRITE setUpdateChannel NOTIFY changed)
    Q_PROPERTY(bool checkUpdatesOnStart READ checkUpdatesOnStart WRITE setCheckUpdatesOnStart NOTIFY changed)
    Q_PROPERTY(QString doubleClickAction READ doubleClickAction WRITE setDoubleClickAction NOTIFY changed)
    Q_PROPERTY(bool closeWhenGameStarts READ closeWhenGameStarts WRITE setCloseWhenGameStarts NOTIFY changed)

    // Appearance
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY changed)
    Q_PROPERTY(int uiScale READ uiScale WRITE setUiScale NOTIFY changed)
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY changed)
    Q_PROPERTY(QString libraryView READ libraryView WRITE setLibraryView NOTIFY changed)
    Q_PROPERTY(bool libraryCovers READ libraryCovers WRITE setLibraryCovers NOTIFY changed)
    Q_PROPERTY(QString cardSize READ cardSize WRITE setCardSize NOTIFY changed)
    Q_PROPERTY(bool sidebarCollapsed READ sidebarCollapsed WRITE setSidebarCollapsed NOTIFY changed)
    // What the look resolves to right now: true for dark, following Windows when the theme is "system".
    Q_PROPERTY(bool dark READ dark NOTIFY changed)

    // Minecraft defaults
    Q_PROPERTY(int memoryMb READ memoryMb WRITE setMemoryMb NOTIFY changed)
    Q_PROPERTY(QString windowMode READ windowMode WRITE setWindowMode NOTIFY changed)
    Q_PROPERTY(int windowWidth READ windowWidth WRITE setWindowWidth NOTIFY changed)
    Q_PROPERTY(int windowHeight READ windowHeight WRITE setWindowHeight NOTIFY changed)
    Q_PROPERTY(bool javaAutomatic READ javaAutomatic WRITE setJavaAutomatic NOTIFY changed)
    Q_PROPERTY(QString javaOverride READ javaOverride WRITE setJavaOverride NOTIFY changed)
    Q_PROPERTY(QString consoleMode READ consoleMode WRITE setConsoleMode NOTIFY changed)

    // Sharing and privacy
    Q_PROPERTY(bool discordPresence READ discordPresence WRITE setDiscordPresence NOTIFY changed)
    Q_PROPERTY(QString discordApplicationId READ discordApplicationId WRITE setDiscordApplicationId NOTIFY changed)
    Q_PROPERTY(QString discordDetail READ discordDetail WRITE setDiscordDetail NOTIFY changed)
    Q_PROPERTY(bool showOnline READ showOnline WRITE setShowOnline NOTIFY changed)
    Q_PROPERTY(bool showPlaying READ showPlaying WRITE setShowPlaying NOTIFY changed)
    Q_PROPERTY(bool showLibrary READ showLibrary WRITE setShowLibrary NOTIFY changed)
    Q_PROPERTY(bool optimizeResourcePacks READ optimizeResourcePacks WRITE setOptimizeResourcePacks NOTIFY changed)

    // Defaults, and which settings differ from them
    Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)
    Q_PROPERTY(QStringList changedKeys READ changedKeys NOTIFY changed)

    // What this build can really do. A row whose key is missing or false has nothing behind it.
    Q_PROPERTY(QVariantMap has READ has NOTIFY changed)

    // Read only facts the page shows next to the values
    Q_PROPERTY(QVariantList languages READ languages NOTIFY languagesChanged)
    Q_PROPERTY(QString appliedLanguage READ appliedLanguage NOTIFY changed)
    Q_PROPERTY(int appliedUiScale READ appliedUiScale CONSTANT)
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY changed)
    Q_PROPERTY(QVariantList accentChoices READ accentChoices CONSTANT)
    Q_PROPERTY(int systemMemoryMb READ systemMemoryMb CONSTANT)
    Q_PROPERTY(int defaultMemoryMb READ defaultMemoryMb CONSTANT)
    Q_PROPERTY(int recommendedMinMb READ recommendedMinMb CONSTANT)
    Q_PROPERTY(int recommendedMaxMb READ recommendedMaxMb CONSTANT)
    Q_PROPERTY(int memoryFloorMb READ memoryFloorMb CONSTANT)
    Q_PROPERTY(int memoryCeilingMb READ memoryCeilingMb CONSTANT)
    Q_PROPERTY(QVariantList javaInstalls READ javaInstalls NOTIFY changed)
    Q_PROPERTY(QVariantList instanceFolders READ instanceFolders NOTIFY foldersChanged)
    Q_PROPERTY(QVariantMap overrides READ overrides WRITE setOverrides NOTIFY overridesChanged)

    // Updates. state: idle, checking, current, available, failed
    Q_PROPERTY(QString updateState READ updateState NOTIFY updateChanged)
    Q_PROPERTY(QString updateVersion READ updateVersion NOTIFY updateChanged)
    Q_PROPERTY(QString updateSummary READ updateSummary NOTIFY updateChanged)
    Q_PROPERTY(QString updateError READ updateError NOTIFY updateChanged)
    Q_PROPERTY(double updateProgress READ updateProgress NOTIFY updateChanged)
    Q_PROPERTY(double lastUpdateCheck READ lastUpdateCheck NOTIFY updateChanged)

    // About
    Q_PROPERTY(QString buildCommit READ buildCommit CONSTANT)
    Q_PROPERTY(QString buildDate READ buildDate CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString platformName READ platformName CONSTANT)
    Q_PROPERTY(QString channelName READ channelName CONSTANT)
    Q_PROPERTY(QVariantList releaseNotes READ releaseNotes NOTIFY releaseNotesChanged)
    Q_PROPERTY(QVariantList credits READ credits CONSTANT)
    Q_PROPERTY(QVariantList links READ links CONSTANT)

   public:
    Settings(App* app, Library* library, QObject* parent = nullptr);

    // The engine that draws the window, so a new language can reach the text in it.
    void setEngine(QQmlEngine* engine) { m_engine = engine; }

    // How many bytes of instances sit in a folder, as far as the storage report has measured.
    void setFolderBytes(std::function<double(const QString&)> sizer) { m_folderBytes = std::move(sizer); }

    QString language() const;
    void setLanguage(const QString& code);
    QString updateChannel() const;
    void setUpdateChannel(const QString& channel);
    bool checkUpdatesOnStart() const;
    void setCheckUpdatesOnStart(bool on);
    QString doubleClickAction() const;
    void setDoubleClickAction(const QString& action);
    bool closeWhenGameStarts() const;
    void setCloseWhenGameStarts(bool on);

    QString theme() const;
    void setTheme(const QString& theme);
    QColor accent() const;
    void setAccent(const QColor& color);
    int uiScale() const;
    void setUiScale(int percent);
    bool reduceMotion() const;
    void setReduceMotion(bool on);
    QString libraryView() const;
    void setLibraryView(const QString& view);
    bool libraryCovers() const { return m_libraryCovers; }
    void setLibraryCovers(bool on);
    QString cardSize() const { return m_cardSize; }
    void setCardSize(const QString& size);
    bool sidebarCollapsed() const;
    void setSidebarCollapsed(bool on);
    bool dark() const;

    int memoryMb() const;
    void setMemoryMb(int mb);
    QString windowMode() const;
    void setWindowMode(const QString& mode);
    int windowWidth() const;
    void setWindowWidth(int width);
    int windowHeight() const;
    void setWindowHeight(int height);
    bool javaAutomatic() const;
    void setJavaAutomatic(bool on);
    QString javaOverride() const;
    void setJavaOverride(const QString& path);
    QString consoleMode() const;
    void setConsoleMode(const QString& mode);

    bool discordPresence() const;
    void setDiscordPresence(bool on);
    QString discordApplicationId() const;
    void setDiscordApplicationId(const QString& id);
    QString discordDetail() const { return m_discordDetail; }
    void setDiscordDetail(const QString& detail);
    bool showOnline() const;
    void setShowOnline(bool on);
    bool showPlaying() const { return m_showPlaying; }
    void setShowPlaying(bool on);
    bool showLibrary() const { return m_showLibrary; }
    void setShowLibrary(bool on);
    bool optimizeResourcePacks() const;
    void setOptimizeResourcePacks(bool on);

    QVariantMap defaults() const { return m_defaults; }
    QStringList changedKeys() const;
    QVariantMap has() const;

    QVariantList languages() const;
    QString appliedLanguage() const;
    int appliedUiScale() const { return m_appliedScale; }
    bool restartNeeded() const { return uiScale() != m_appliedScale; }
    QVariantList accentChoices() const;
    int systemMemoryMb() const { return m_systemMemoryMb; }
    int defaultMemoryMb() const;
    int recommendedMinMb() const;
    int recommendedMaxMb() const;
    int memoryFloorMb() const;
    int memoryCeilingMb() const;
    QVariantList javaInstalls() const;
    QVariantList instanceFolders() const;
    QVariantMap overrides() const;
    void setOverrides(const QVariantMap& map);

    QString updateState() const { return m_updateState; }
    QString updateVersion() const { return m_updateVersion; }
    QString updateSummary() const { return m_updateSummary; }
    QString updateError() const { return m_updateError; }
    double updateProgress() const { return 0; }
    double lastUpdateCheck() const { return m_lastUpdateCheck; }

    QString buildCommit() const;
    QString buildDate() const;
    QString qtVersion() const;
    QString platformName() const;
    QString channelName() const;
    QVariantList releaseNotes() const { return m_releaseNotes; }
    QVariantList credits() const;
    QVariantList links() const;

    Q_INVOKABLE bool isChanged(const QString& key) const;
    Q_INVOKABLE void reset(const QString& key);
    Q_INVOKABLE QVariantList overridesFor(const QString& key) const;
    // Makes every instance follow the default again for this setting.
    Q_INVOKABLE void clearOverrides(const QString& key);

    // Instance folders. The first one is where new instances go.
    Q_INVOKABLE void addInstanceFolder();
    Q_INVOKABLE bool addInstanceFolderPath(const QString& path);
    Q_INVOKABLE void removeInstanceFolder(const QString& path);
    Q_INVOKABLE void restoreInstanceFolder(const QVariantMap& folder, int index);
    Q_INVOKABLE void setPrimaryFolder(const QString& path);
    // Opens the system folder picker for the Java program.
    Q_INVOKABLE void browseJava();

    Q_INVOKABLE void checkForUpdates();
    Q_INVOKABLE void installUpdate();
    Q_INVOKABLE void restart();

    bool eventFilter(QObject* watched, QEvent* event) override;

   signals:
    void changed();
    void languagesChanged();
    void foldersChanged();
    void overridesChanged();
    void updateChanged();
    void releaseNotesChanged();
    // The folder is in the list; its instances show up in the library on their own.
    void instanceFolderAdded(const QString& path);

   private:
    QVariant value(const QString& id) const;
    void put(const QString& id, const QVariant& value);
    Setting* setting(const QString& id) const;
    void registerKeys();
    void watchKeys();
    void applyLook();
    void applyWidgetTheme(bool dark);
    void retranslate();
    void noteChanged(const QString& id);
    QStringList additionalFolders() const;
    QVariantMap folderInfo(const QString& path, bool primary) const;

    App* m_app;
    Library* m_library;
    QPointer<QQmlEngine> m_engine;
    QVariantMap m_defaults;
    int m_appliedScale = 100;
    int m_systemMemoryMb = 0;
    bool m_dark = true;

    // Values with no setting behind them.
    bool m_libraryCovers = true;
    QString m_cardSize = QStringLiteral("medium");
    QString m_discordDetail = QStringLiteral("pack");
    bool m_showPlaying = true;
    bool m_showLibrary = false;

    QString m_updateState = QStringLiteral("idle");
    QString m_updateVersion;
    QString m_updateTag;
    QString m_updateSummary;
    QString m_updateError;
    double m_lastUpdateCheck = 0;
    PortalSettings::UpdateProbe* m_probe = nullptr;

    QVariantList m_releaseNotes;
    mutable QVariantMap m_overrides;
    mutable bool m_overridesFresh = false;
    mutable QVariantList m_javaCache;
    mutable qint64 m_javaStamp = 0;
    std::function<double(const QString&)> m_folderBytes;
};

}  // namespace Portal
