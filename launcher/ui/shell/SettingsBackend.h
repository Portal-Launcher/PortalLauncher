// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "portalsettings/SettingsRank.h"
#include "portalsettings/SettingsSearch.h"
#include "portalsettings/UpdateProbe.h"

class QQmlEngine;
class QQuickItem;
class QEvent;
class QTimer;
class Setting;

namespace Portal {

class App;
class Library;
class SettingsDiscord;
class SettingsMore;

// The launcher's global settings as the settings page sees them. Each property
// reads and writes one stored value (or a few), writing saves it and applies it
// at once, and `changed` says something moved. Values that an instance can
// override are the defaults every instance starts from.
//
// A few names of the page's contract have nothing behind them in the launcher
// yet. `has` says which, the page leaves those rows out, and the properties
// only hold their default so that nothing reading them trips.
class Settings : public QObject {
    Q_OBJECT

    // General
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY changed)
    Q_PROPERTY(QString updateChannel READ updateChannel WRITE setUpdateChannel NOTIFY changed)
    Q_PROPERTY(bool checkUpdatesOnStart READ checkUpdatesOnStart WRITE setCheckUpdatesOnStart NOTIFY changed)
    // Hours between the checks the updater makes by itself.
    Q_PROPERTY(int updateIntervalHours READ updateIntervalHours WRITE setUpdateIntervalHours NOTIFY changed)
    // Seconds played in every instance that counts toward the total, as the launcher keeps it.
    Q_PROPERTY(double totalPlayTime READ totalPlayTime NOTIFY playTimeChanged)
    Q_PROPERTY(QString doubleClickAction READ doubleClickAction WRITE setDoubleClickAction NOTIFY changed)
    Q_PROPERTY(bool closeWhenGameStarts READ closeWhenGameStarts WRITE setCloseWhenGameStarts NOTIFY changed)

    // Appearance
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY changed)
    Q_PROPERTY(int uiScale READ uiScale WRITE setUiScale NOTIFY changed)
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY changed)
    Q_PROPERTY(bool controller READ controller WRITE setController NOTIFY changed)
    Q_PROPERTY(QString libraryView READ libraryView WRITE setLibraryView NOTIFY changed)
    Q_PROPERTY(bool libraryCovers READ libraryCovers WRITE setLibraryCovers NOTIFY changed)
    Q_PROPERTY(QString cardSize READ cardSize WRITE setCardSize NOTIFY changed)
    Q_PROPERTY(bool sidebarCollapsed READ sidebarCollapsed WRITE setSidebarCollapsed NOTIFY changed)
    // What the theme comes to right now: true for the dark look. Follows the system while the theme is "system".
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
    // "pack": what the switches of the Discord card say. "minecraft": only that Minecraft is being played.
    Q_PROPERTY(QString discordDetail READ discordDetail WRITE setDiscordDetail NOTIFY changed)
    Q_PROPERTY(bool showOnline READ showOnline WRITE setShowOnline NOTIFY changed)
    Q_PROPERTY(bool showPlaying READ showPlaying WRITE setShowPlaying NOTIFY changed)
    Q_PROPERTY(bool showLibrary READ showLibrary WRITE setShowLibrary NOTIFY changed)
    Q_PROPERTY(bool optimizeResourcePacks READ optimizeResourcePacks WRITE setOptimizeResourcePacks NOTIFY changed)

    // Defaults, and which settings differ from them
    Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)
    Q_PROPERTY(QStringList changedKeys READ changedKeys NOTIFY changed)

    // What this build really does. A row whose key is missing or false has nothing behind it and is left out.
    Q_PROPERTY(QVariantMap has READ has NOTIFY changed)
    // Settings sync is somebody else's backend; its section shows once that is part of the build.
    Q_PROPERTY(bool syncAvailable READ syncAvailable CONSTANT)

    // Read only facts the page shows next to the values
    Q_PROPERTY(QVariantList languages READ languages NOTIFY languagesChanged)
    Q_PROPERTY(QString appliedLanguage READ appliedLanguage NOTIFY changed)
    Q_PROPERTY(int appliedUiScale READ appliedUiScale CONSTANT)
    // The largest interface size that fits this screen.
    Q_PROPERTY(int largestUiScale READ largestUiScale CONSTANT)
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY changed)
    Q_PROPERTY(QVariantList accentChoices READ accentChoices NOTIFY retranslated)
    Q_PROPERTY(int systemMemoryMb READ systemMemoryMb CONSTANT)
    Q_PROPERTY(int defaultMemoryMb READ defaultMemoryMb CONSTANT)
    Q_PROPERTY(int recommendedMinMb READ recommendedMinMb CONSTANT)
    Q_PROPERTY(int recommendedMaxMb READ recommendedMaxMb CONSTANT)
    Q_PROPERTY(int memoryFloorMb READ memoryFloorMb CONSTANT)
    Q_PROPERTY(int memoryCeilingMb READ memoryCeilingMb CONSTANT)
    Q_PROPERTY(QVariantList javaInstalls READ javaInstalls NOTIFY changed)
    Q_PROPERTY(QVariantList instanceFolders READ instanceFolders NOTIFY foldersChanged)
    Q_PROPERTY(QVariantMap overrides READ overrides WRITE setOverrides NOTIFY overridesChanged)

    // One switch for the whole launcher: whether the rows only a guide or a pack author asks for are on the page.
    Q_PROPERTY(bool advanced READ advanced WRITE setAdvanced NOTIFY advancedChanged)
    // Every setting that is one plain value, by key. See SettingsMore.
    Q_PROPERTY(QObject* more READ more CONSTANT)
    // The example of the Discord card and the state of the connection. See SettingsDiscord.
    Q_PROPERTY(QObject* discord READ discord CONSTANT)

    // Updates. state: idle, checking, current, available, failed
    Q_PROPERTY(QString updateState READ updateState NOTIFY updateChanged)
    Q_PROPERTY(QString updateVersion READ updateVersion NOTIFY updateChanged)
    Q_PROPERTY(QString updateSummary READ updateSummary NOTIFY updateChanged)
    Q_PROPERTY(QString updateError READ updateError NOTIFY updateChanged)
    Q_PROPERTY(double updateProgress READ updateProgress CONSTANT)
    Q_PROPERTY(double lastUpdateCheck READ lastUpdateCheck NOTIFY updateChanged)

    // About
    Q_PROPERTY(QString buildCommit READ buildCommit CONSTANT)
    Q_PROPERTY(QString buildDate READ buildDate CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString platformName READ platformName CONSTANT)
    Q_PROPERTY(QString channelName READ channelName CONSTANT)
    Q_PROPERTY(QString copyright READ copyright CONSTANT)
    Q_PROPERTY(QVariantList releaseNotes READ releaseNotes CONSTANT)
    Q_PROPERTY(QVariantList credits READ credits NOTIFY retranslated)
    Q_PROPERTY(QVariantList links READ links CONSTANT)

   public:
    Settings(App* app, Library* library, QObject* parent = nullptr);

    // The engine that draws the window, so a new language reaches the text in it.
    void setEngine(QQmlEngine* engine) { m_engine = engine; }

    // How many bytes of instances sit in a folder, as far as the storage report has measured.
    void setFolderBytes(std::function<double(const QString&)> sizer)
    {
        m_folderBytes = std::move(sizer);
        m_foldersShownFresh = false;
    }

    QString language() const;
    void setLanguage(const QString& code);
    QString updateChannel() const;
    void setUpdateChannel(const QString& channel);
    bool checkUpdatesOnStart() const;
    void setCheckUpdatesOnStart(bool on);
    int updateIntervalHours() const;
    void setUpdateIntervalHours(int hours);
    double totalPlayTime() const;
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
    bool controller() const;
    void setController(bool on);
    QString libraryView() const;
    void setLibraryView(const QString& view);
    bool libraryCovers() const { return true; }
    void setLibraryCovers(bool) {}
    QString cardSize() const { return QStringLiteral("medium"); }
    void setCardSize(const QString&) {}
    bool sidebarCollapsed() const;
    void setSidebarCollapsed(bool on);
    bool dark() const { return m_dark; }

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
    QString discordDetail() const;
    void setDiscordDetail(const QString& detail);
    bool showOnline() const { return true; }
    void setShowOnline(bool) {}
    bool showPlaying() const;
    void setShowPlaying(bool on);
    bool showLibrary() const { return false; }
    void setShowLibrary(bool) {}
    bool optimizeResourcePacks() const;
    void setOptimizeResourcePacks(bool on);

    QVariantMap defaults() const { return m_defaults; }
    QStringList changedKeys() const;
    QVariantMap has() const;
    bool syncAvailable() const;

    QVariantList languages() const;
    QString appliedLanguage() const;
    int appliedUiScale() const;
    int largestUiScale() const;
    bool restartNeeded() const { return uiScale() != appliedUiScale(); }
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

    bool advanced() const;
    void setAdvanced(bool on);
    QObject* more() const;
    QObject* discord() const;

    QString updateState() const { return m_updateState; }
    QString updateVersion() const { return m_updateVersion; }
    QString updateSummary() const { return m_updateSummary; }
    QString updateError() const { return m_updateError; }
    // The installing is done by the updater program after this one has left, so there is no progress to show here.
    double updateProgress() const { return 0; }
    double lastUpdateCheck() const { return m_lastUpdateCheck; }

    QString buildCommit() const;
    QString buildDate() const;
    QString qtVersion() const;
    QString platformName() const;
    QString channelName() const;
    QString copyright() const;
    QVariantList releaseNotes() const { return {}; }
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
    // False when nothing was removed, so the page does not offer to undo it.
    Q_INVOKABLE bool removeInstanceFolder(const QString& path);
    Q_INVOKABLE void restoreInstanceFolder(const QVariantMap& folder, int index);
    Q_INVOKABLE void setPrimaryFolder(const QString& path);
    // Opens the system file picker for the Java program.
    Q_INVOKABLE void browseJava();

    Q_INVOKABLE void checkForUpdates();
    // The daily look while the window is open: nothing is held still, and a new version is told in a toast.
    void checkForUpdatesInBackground();
    Q_INVOKABLE void installUpdate();
    Q_INVOKABLE void restart();
    // The license Portal is released under, as Markdown.
    Q_INVOKABLE QString licenseText() const;
    // What a search can find in each pane, read from the panes' own files: url to { text, keys }.
    // Read once; the files do not change while the launcher runs.
    Q_INVOKABLE QVariantMap paneIndex(const QStringList& urls) const;
    // What a search looks for in what was typed: the words that carry meaning, plural endings off.
    Q_INVOKABLE QStringList searchWords(const QString& query) const;
    // Every row of the panes, for the command palette, read from their files:
    // [{ label, description, keywords, group, section, sectionKey, advanced }].
    // `sections` is [{ key, title, url }].
    Q_INVOKABLE QVariantList searchRows(const QVariantList& sections) const;
    // How well one row answers what was typed (see portalsettings/SettingsRank): 0 is no answer.
    // With `slips` off a word one letter out finds nothing, which is how the command palette asks first.
    Q_INVOKABLE double searchScore(const QString& answers, const QString& label, const QString& keywords, const QString& group,
                                   const QString& description, const QString& query, bool slips = true) const;
    // The same over every row of the panes, read from their files, so sections can be put in
    // order before they are built: { sections: { key: best score }, best, top: { label, sectionKey },
    // nearest: { label, sectionKey, section } } where nearest is only there when nothing answers.
    Q_INVOKABLE QVariantMap searchRank(const QVariantList& sections, const QString& query) const;
    // Puts `item` just before `sibling` among their parent's children, which a Column lays out in
    // that order: how the page puts its results best first. QML cannot ask an item this itself.
    Q_INVOKABLE void placeBefore(QQuickItem* item, QQuickItem* sibling) const;

    bool eventFilter(QObject* watched, QEvent* event) override;

   signals:
    void changed();
    void advancedChanged();
    void languagesChanged();
    // The language in use changed, so the names made here read differently now.
    void retranslated();
    void foldersChanged();
    void overridesChanged();
    void updateChanged();
    void playTimeChanged();
    // The folder is in the list; its instances show up in the library on their own.
    void instanceFolderAdded(const QString& path);

   private:
    QVariant value(const QString& id) const;
    void put(const QString& id, const QVariant& value);
    Setting* setting(const QString& id) const;
    void registerKeys();
    void watchKeys();
    void applyLook();
    void applyWidgetTheme();
    void retranslate();
    void noteChanged(const QString& id);
    bool foldersLocked();
    QStringList additionalFolders() const;
    void countFolders();
    void foldersCounted(const QVariantList& folders);
    void readLastCheck();
    void finishCheck(const PortalSettings::UpdateAnswer& answer);
    void clearPlainOverrides(const QString& key);

    // The rows of every pane as last read for a search, and the query last read.
    struct IndexRow {
        QString sectionKey;
        QString section;
        PortalSettings::SearchRow row;
    };
    const QList<IndexRow>& searchIndex(const QVariantList& sections) const;
    const PortalSettings::RankQuery& rankQueryFor(const QString& query) const;
    mutable QList<IndexRow> m_searchIndex;
    mutable QStringList m_searchUrls;
    mutable PortalSettings::RankQuery m_rankQuery;
    mutable bool m_rankQueryRead = false;

    // What `clearOverrides` took from each instance for a plain setting, so its Undo can give it back.
    struct Cleared {
        QString instanceId;
        QVariantMap values;
    };
    QHash<QString, QList<Cleared>> m_cleared;

    App* m_app;
    Library* m_library;
    SettingsMore* m_more = nullptr;
    SettingsDiscord* m_discord = nullptr;
    QPointer<QQmlEngine> m_engine;
    QVariantMap m_defaults;
    int m_systemMemoryMb = 0;
    bool m_dark = true;
    // Decided once: both look at the disk.
    bool m_updaterThere = false;

    QString m_updateState = QStringLiteral("idle");
    bool m_backgroundCheck = false;
    QString m_updateVersion;
    QString m_updateTag;
    QString m_updateSummary;
    QString m_updateError;
    double m_lastUpdateCheck = 0;
    PortalSettings::UpdateProbe* m_probe = nullptr;

    mutable QVariantMap m_overrides;
    mutable bool m_overridesFresh = false;
    mutable QVariantList m_javaCache;
    mutable qint64 m_javaStamp = 0;
    std::function<double(const QString&)> m_folderBytes;
    // The instance folders as last counted on a worker thread, without their sizes.
    QVariantList m_folders;
    // The same with their sizes, as the page last read them. Asking the storage report for a
    // folder's size walks every instance, and each folder row reads the list several times.
    mutable QVariantList m_foldersShown;
    mutable bool m_foldersShownFresh = false;
    bool m_countingFolders = false;
    bool m_countFoldersAgain = false;
    QTimer* m_folderTimer = nullptr;
};

}  // namespace Portal
