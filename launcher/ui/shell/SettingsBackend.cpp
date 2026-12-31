// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsBackend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QProcess>
#include <QScreen>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStyleHints>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <QtConcurrentRun>
#include <QtQml/qqml.h>

#include <algorithm>
#include <utility>
#include <private/qhighdpiscaling_p.h>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "ActivityLedger.h"
#include "Application.h"
#include "tools/PackSquash.h"
#include "BaseInstance.h"
#include "BuildConfig.h"
#include "Restart.h"
#include "FileSystem.h"
#include "HardwareInfo.h"
#include "InstanceItem.h"
#include "Gamepad.h"
#include "InstanceList.h"
#include "Json.h"
#include "SettingsDiscord.h"
#include "SettingsMore.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "SharedWorlds.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "portalsettings/AppearanceValues.h"
#include "portalsettings/CreditsParser.h"
#include "portalsettings/DiskScan.h"
#include "portalsettings/MemoryAdvice.h"
#include "portalsettings/PaneIndex.h"
#include "portalsettings/SettingsCatalog.h"
#include "portalsettings/SettingsChecks.h"
#include "portalsettings/SettingsInherit.h"
#include "portalsettings/SettingsSearch.h"
#include "portalperf/FolderTally.h"
#include "settings/InstanceDirList.h"
#include "store/CloudFolders.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "translations/TranslationsModel.h"
#include "ui/themes/ThemeManager.h"
#include "updater/ExternalUpdater.h"
#include "updater/SelfUpdate.h"
#include "updater/SelfUpdateService.h"
#include "updater/UpdateSettings.h"
#include "portalaccount/PlayLedger.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

// The credits document is in a resource of the main program, which may not have
// registered it yet when the window is first created.
static void initDocuments()
{
    Q_INIT_RESOURCE(documents);
}

namespace Portal {

namespace {

// The interface size a fresh install starts at. On a desk that is 100%. Started from Steam's
// controller interface the screen is a television across the room or a Steam Deck in the hand,
// so the page is made about 1100 wide, never so large the window no longer fits the screen.
int naturalScale()
{
    const bool deck = Portal::Gamepad::onSteamDeck();
    if (!deck && !Portal::Gamepad::startedBigScreen())
        return 100;
    const QScreen* screen = QGuiApplication::primaryScreen();
    if (!screen)
        return deck ? 125 : 100;
    // In the system's own units, before Portal's size is applied.
    const QSize room = screen->size();
    int want = qRound(room.width() * 100.0 / 1100.0);
    if (deck)
        want = std::max(want, 125);
    // The window can be no smaller than 960 by 600.
    const int fit = std::min(room.width() * 100 / 960, room.height() * 100 / 600);
    const int step = PortalSettings::kScaleStep;
    return PortalSettings::cleanScale(std::max(100, std::min(want, fit)) / step * step);
}

// A scripted run must not open dialogs, start programs or restart anything.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

// The library page reads these two (what a double click does, and which view it opens
// in), so their rows are shown. See has().
constexpr bool kLibraryReadsSettings = true;

// The size the interface was started at. Qt takes it only while no window exists, so it is
// set once per run, and a change made later waits for the next start.
int s_appliedScale = 0;

// The largest interface size at which the window, 960 by 600 at the least, still fits the main
// screen. A screen measures smaller by the size already applied, so that is taken back out.
int largestScale()
{
    const QScreen* screen = QGuiApplication::primaryScreen();
    if (!screen)
        return PortalSettings::kScaleMax;
    const qreal applied = s_appliedScale > 0 ? s_appliedScale / 100.0 : 1.0;
    const QSizeF room = QSizeF(screen->size()) * applied;
    const int fit = int(std::min(room.width() * 100 / 960, room.height() * 100 / 600));
    const int step = PortalSettings::kScaleStep;
    return std::clamp(fit / step * step, 100, PortalSettings::kScaleMax);
}

// The ids of everything the page reads, so a change made elsewhere (the classic dialog) shows up here.
const QStringList kWatched = { "Language",
                               "UpdaterBetaChannel",
                               "EditInstanceOnDoubleClick",
                               "CloseAfterLaunch",
                               "PortalTheme",
                               "PortalAccent",
                               "PortalUiScale",
                               "PortalReduceMotion",
                               "PortalSnow",
                               "PortalController",
                               "PortalLibraryView",
                               "PortalSidebarCollapsed",
                               "MaxMemAlloc",
                               "LaunchMaximized",
                               "MinecraftWinWidth",
                               "MinecraftWinHeight",
                               "AutomaticJavaDownload",
                               "AutomaticJavaSwitch",
                               "JavaPath",
                               "ShowConsole",
                               "ShowConsoleOnError",
                               "DiscordPresenceEnabled",
                               "DiscordClientId",
                               "DiscordDetail",
                               "ShowWhatIPlay",
                               "TellFriendsMods",
                               "FriendsFollowServers",
                               "OptimizeSharedPacks",
                               "InstanceDir",
                               "AdditionalInstanceDirs",
                               "ApplicationTheme",
                               "MinMemAlloc" };

// The properties with a stored value behind them: the ones that can differ from their default.
const QStringList kStored = {
    "language",    "updateChannel",   "autoUpdate",           "doubleClickAction", "closeWhenGameStarts", "theme",
    "accent",      "uiScale",         "reduceMotion",         "controller",        "libraryView",         "sidebarCollapsed",
    "memoryMb",    "windowMode",      "windowWidth",          "windowHeight",      "javaAutomatic",       "javaOverride",
    "consoleMode", "discordPresence", "discordApplicationId", "discordDetail",     "showPlaying",         "optimizeResourcePacks",
    "tellWorldMods", "snow", "followServers"
};

QString cleanPath(const QString& path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

// The same folder, however it was written down.
bool samePath(const QString& a, const QString& b)
{
    auto solid = [](const QString& path) {
        const QString canonical = QDir(path).canonicalPath();
        return canonical.isEmpty() ? cleanPath(path) : canonical;
    };
#ifdef Q_OS_WIN
    return solid(a).compare(solid(b), Qt::CaseInsensitive) == 0;
#else
    return solid(a) == solid(b);
#endif
}

QString memoryText(int mb)
{
    const double gb = mb / 1024.0;
    return QCoreApplication::translate("Portal::Settings", "%1 GB").arg(QLocale().toString(gb, 'f', qAbs(gb - qRound(gb)) < 0.01 ? 0 : 1));
}

// "21.0.8" or "1.8.0_462" to the version people say aloud: 21, 8.
int javaMajor(const QString& version)
{
    static const QRegularExpression separators(QStringLiteral("[._+-]"));
    const QStringList parts = version.split(separators);
    int major = parts.value(0).toInt();
    if (major == 1)
        major = parts.value(1).toInt();
    return major;
}

bool systemDark()
{
    return QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light;
}

// What a row covers in an instance: the switch, and the values behind it that are this row's and no other's.
struct InstanceRow {
    QString gate;
    QStringList ids;
};

InstanceRow instanceRow(const QString& key)
{
    if (key == QLatin1String("memoryMb"))
        return { QStringLiteral("OverrideMemory"), { QStringLiteral("MaxMemAlloc") } };
    if (key == QLatin1String("windowMode")) {
        return { QStringLiteral("OverrideWindow"),
                 { QStringLiteral("LaunchMaximized"), QStringLiteral("MinecraftWinWidth"), QStringLiteral("MinecraftWinHeight") } };
    }
    if (key == QLatin1String("javaAutomatic"))
        return { QStringLiteral("OverrideJavaLocation"), { QStringLiteral("JavaPath") } };
    const PortalSettings::CatalogEntry* one = PortalSettings::findEntry(PortalSettings::instanceCatalog(), key);
    if (!one || !*one->gate)
        return {};
    return { QString::fromLatin1(one->gate), { QString::fromLatin1(one->id) } };
}

PortalSettings::InheritStore inheritStore(SettingsObject* mine)
{
    SettingsObject* launcher = APPLICATION->settings();
    return { [mine](const QString& id) { return mine->contains(id) ? mine->get(id) : QVariant(); },
             [launcher](const QString& id) { return launcher->contains(id) ? launcher->get(id) : QVariant(); },
             [mine](const QString& id, const QVariant& value) { mine->set(id, value); },
             [mine](const QString& id) { mine->reset(id); } };
}

// Everything the list of instances with a value of their own is worked out from.
bool countsForOverrides(const QString& id)
{
    static const QSet<QString> ids = [] {
        QSet<QString> out{ QStringLiteral("AutomaticJava") };
        for (const PortalSettings::CatalogEntry& entry : PortalSettings::instanceCatalog()) {
            if (!*entry.gate)
                continue;
            out.insert(QString::fromLatin1(entry.id));
            out.insert(QString::fromLatin1(entry.gate));
        }
        return out;
    }();
    return ids.contains(id);
}

bool onThisPlatform(const PortalSettings::CatalogEntry& entry)
{
#ifdef Q_OS_LINUX
    Q_UNUSED(entry);
    return true;
#else
    return entry.platform == PortalSettings::Platform::Any;
#endif
}

// An instance's own value of a plain setting, in the few words its list on the Settings page shows.
QString plainText(const PortalSettings::CatalogEntry& entry, const QVariant& stored)
{
    const QVariant page = PortalSettings::toPage(entry, stored);
    if (page.typeId() == QMetaType::Bool)
        return page.toBool() ? Settings::tr("on") : Settings::tr("off");
    const QString text = page.toString();
    if (text.isEmpty())
        return Settings::tr("empty");
    return text.size() > 40 ? text.left(39) + QChar(0x2026) : text;
}

}  // namespace

Settings::Settings(App* app, Library* library, QObject* parent) : QObject(parent), m_app(app), m_library(library)
{
    initDocuments();
    m_systemMemoryMb = static_cast<int>(HardwareInfo::totalRamMiB());
    registerKeys();
    watchKeys();
    m_more = new SettingsMore(this);
    m_discord = new SettingsDiscord(m_library, this);
    // A search for Java found something: the list of installations reads differently now.
    connect(m_more, &SettingsMore::javaFound, this, [this] {
        m_javaStamp = 0;
        emit changed();
    });

    // The look follows the system while the theme is "system".
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { applyLook(); });
    // A translation somebody is working on installs itself when its file changes; the window has to hear about it too.
    qApp->installEventFilter(this);
    if (TranslationsModel* model = APPLICATION->translations()) {
        connect(model, &QAbstractItemModel::modelReset, this, &Settings::languagesChanged);
        connect(model, &QAbstractItemModel::rowsInserted, this, &Settings::languagesChanged);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &Settings::languagesChanged);
        connect(model, &QAbstractItemModel::dataChanged, this, &Settings::languagesChanged);
    }
    // What hangs on the whole library is worked out a moment after the last change of a burst,
    // in a frame of its own: the folders are counted on a worker thread, and the overrides,
    // which read three settings of every instance, are read again only then.
    // Whoever says the folders changed (this class, or the storage report through the window)
    // makes the next read work the sizes out again.
    connect(this, &Settings::foldersChanged, this, [this] { m_foldersShownFresh = false; });
    m_folderTimer = new QTimer(this);
    m_folderTimer->setSingleShot(true);
    m_folderTimer->setInterval(250);
    connect(m_folderTimer, &QTimer::timeout, this, [this] {
        m_overridesFresh = false;
        emit overridesChanged();
        countFolders();
    });
    m_folderTimer->start();
    connect(m_library, &Library::changed, m_folderTimer, qOverload<>(&QTimer::start));
    connect(m_library, &Library::missingFolderChanged, m_folderTimer, qOverload<>(&QTimer::start));
    m_overridesTimer = new QTimer(this);
    m_overridesTimer->setSingleShot(true);
    m_overridesTimer->setInterval(250);
    connect(m_overridesTimer, &QTimer::timeout, this, &Settings::overridesChanged);
    connect(APPLICATION->settings(), &SettingsObject::SettingChanged, this, &Settings::noteOverride);
    connect(APPLICATION->settings(), &SettingsObject::settingReset, this, &Settings::noteOverride);

    // The saved interface size has to be in place before the first window is made.
    if (s_appliedScale == 0) {
        s_appliedScale = uiScale();
        if (s_appliedScale != 100)
            QHighDpiScaling::setGlobalFactor(s_appliedScale / 100.0);
    }
    m_dark = PortalSettings::themeIsDark(theme(), systemDark());
    applyWidgetTheme();

    // Update automatically and the channel can change in the installer while this runs.
    SelfUpdate::Service* updates = SelfUpdate::Service::get();
    connect(updates->settings(), &SelfUpdate::UpdateSettings::changed, this, &Settings::changed);
    connect(updates->flow(), &SelfUpdate::Flow::changed, this, &Settings::updateChanged);

    // The total is the instances' own counts added up; it grows each time a game ends and an
    // instance's row changes, and moves when instances come or go.
    if (InstanceList* instances = APPLICATION->instances()) {
        connect(instances, &QAbstractItemModel::dataChanged, this, &Settings::playTimeChanged);
        connect(instances, &QAbstractItemModel::rowsInserted, this, &Settings::playTimeChanged);
        connect(instances, &QAbstractItemModel::rowsRemoved, this, &Settings::playTimeChanged);
    }
}

Setting* Settings::setting(const QString& id) const
{
    return APPLICATION->settings()->getSetting(id).get();
}

QVariant Settings::value(const QString& id) const
{
    return APPLICATION->settings()->get(id);
}

void Settings::put(const QString& id, const QVariant& value)
{
    APPLICATION->settings()->set(id, value);
}

void Settings::registerKeys()
{
    SettingsObject* s = APPLICATION->settings();
    // Keys of the new window. They sit in the same file as the launcher's own.
    s->getOrRegisterSetting("PortalTheme", QStringLiteral("dark"));
    s->getOrRegisterSetting("PortalAccent", PortalSettings::defaultAccent());
    s->getOrRegisterSetting("PortalUiScale", naturalScale());
    s->getOrRegisterSetting("PortalReduceMotion", false);
    s->getOrRegisterSetting("PortalSnow", true);
    s->getOrRegisterSetting("PortalController", true);
    s->getOrRegisterSetting("PortalLibraryView", QStringLiteral("grid"));
    s->getOrRegisterSetting("PortalSidebarCollapsed", false);
    s->getOrRegisterSetting("PortalAdvancedSettings", false);

    // The launcher's own defaults are the defaults here: "reset" means what a fresh install has.
    auto def = [this](const char* id) {
        const Setting* found = setting(QString::fromLatin1(id));
        return found ? found->defValue() : QVariant();
    };
    m_defaults =
        QVariantMap{ { "language", QString() },
                     { "updateChannel", QStringLiteral("stable") },
                     { "autoUpdate", true },
                     { "doubleClickAction", def("EditInstanceOnDoubleClick").toBool() ? QStringLiteral("open") : QStringLiteral("play") },
                     { "closeWhenGameStarts", def("CloseAfterLaunch").toBool() },
                     { "theme", QStringLiteral("dark") },
                     { "accent", PortalSettings::defaultAccent() },
                     { "uiScale", naturalScale() },
                     { "reduceMotion", false },
                     { "snow", true },
                     { "controller", true },
                     { "libraryView", QStringLiteral("grid") },
                     { "libraryCovers", true },
                     { "cardSize", QStringLiteral("medium") },
                     { "sidebarCollapsed", false },
                     { "memoryMb", def("MaxMemAlloc").toInt() },
                     { "windowMode", def("LaunchMaximized").toBool() ? QStringLiteral("maximized") : QStringLiteral("windowed") },
                     { "windowWidth", def("MinecraftWinWidth").toInt() },
                     { "windowHeight", def("MinecraftWinHeight").toInt() },
                     { "javaAutomatic", def("AutomaticJavaSwitch").toBool() },
                     { "javaOverride", QString() },
                     { "consoleMode", def("ShowConsole").toBool()          ? QStringLiteral("always")
                                      : def("ShowConsoleOnError").toBool() ? QStringLiteral("crash")
                                                                           : QStringLiteral("never") },
                     { "discordPresence", def("DiscordPresenceEnabled").toBool() },
                     { "discordApplicationId", QString() },
                     { "discordDetail", QStringLiteral("pack") },
                     { "showOnline", true },
                     { "showPlaying", def("ShowWhatIPlay").toBool() },
                     { "tellWorldMods", def("TellFriendsMods").toBool() },
                     { "followServers", def("FriendsFollowServers").toBool() },
                     { "showLibrary", false },
                     { "optimizeResourcePacks", def("OptimizeSharedPacks").toBool() } };
}

void Settings::watchKeys()
{
    for (const QString& id : kWatched) {
        if (Setting* s = setting(id)) {
            connect(s, &Setting::SettingChanged, this, [this](const Setting& changed, const QVariant&) { noteChanged(changed.id()); });
            connect(s, &Setting::settingReset, this, [this](const Setting& changed) { noteChanged(changed.id()); });
        }
    }
}

void Settings::noteChanged(const QString& id)
{
    if (id == QLatin1String("PortalTheme"))
        applyLook();
    if (id == QLatin1String("InstanceDir") || id == QLatin1String("AdditionalInstanceDirs"))
        countFolders();
    if (id == QLatin1String("JavaPath"))
        m_javaStamp = 0;
    emit changed();
}

// ---- General

QString Settings::language() const
{
    // Empty while Portal follows the PC's language: the pickers show that as their first choice.
    return value("Language").toString();
}

void Settings::setLanguage(const QString& code)
{
    TranslationsModel* model = APPLICATION->translations();
    if (!model || code == language())
        return;
    bool known = code.isEmpty();
    for (const QVariant& entry : languages())
        known = known || entry.toMap().value("code").toString() == code;
    if (!known)
        return;
    // Use it now, and remember the choice (none, to follow the PC).
    model->selectLanguage(code);
    put("Language", code);
    retranslate();
}

void Settings::retranslate()
{
    // What the search knows of the rows is in the language before.
    m_searchUrls.clear();
    m_searchIndex.clear();
    if (m_engine)
        m_engine->retranslate();
    emit retranslated();
    // the names in the list are words too ("Same as this PC")
    emit languagesChanged();
    emit changed();
}

bool Settings::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::LanguageChange && watched == qApp)
        QMetaObject::invokeMethod(this, &Settings::retranslate, Qt::QueuedConnection);
    return QObject::eventFilter(watched, event);
}

QVariantList Settings::languages() const
{
    QVariantList list;
    TranslationsModel* model = APPLICATION->translations();
    if (!model)
        return list;
    // First, the choice to follow the PC, named with what that gives now. Then every language Portal is translated into.
    QString systemName;
    const QVariantList all = model->languageList();
    for (const QVariant& entry : all)
        if (entry.toMap().value("code").toString() == model->systemLanguage())
            systemName = entry.toMap().value("name").toString();
    list.append(QVariantMap{ { "code", QString() },
                             { "name", tr("Same as this PC (%1)").arg(systemName) } });
    for (const QVariant& entry : all) {
        // One picked before stays, or the row would show another as picked.
        if (const QString code = entry.toMap().value("code").toString(); code != language() && !TranslationsModel::canShow(code))
            continue;
        list.append(entry);
    }
    return list;
}

bool Settings::languagesLeftOut() const
{
    const TranslationsModel* model = APPLICATION->translations();
    const QVariantList all = model ? model->languageList() : QVariantList();
    return std::any_of(all.begin(), all.end(), [](const QVariant& entry) { return !TranslationsModel::canShow(entry.toMap().value("code").toString()); });
}

QString Settings::appliedLanguage() const
{
    return APPLICATION->translations() ? APPLICATION->translations()->selectedLanguage() : QStringLiteral("en_US");
}

// The channel and Update automatically are the values the installer shares
// (HKCU\Software\PortalLauncher\Update): one truth, read where it is kept.
QString Settings::updateChannel() const
{
    return SelfUpdate::Service::get()->following();
}

void Settings::setUpdateChannel(const QString& channel)
{
    SelfUpdate::Service* updates = SelfUpdate::Service::get();
    if (channel != updates->following())
        updates->follow(channel);
    const bool beta = updates->following() != QLatin1String("stable");
    put("UpdaterBetaChannel", beta);
    if (ExternalUpdater* updater = APPLICATION->updater())
        updater->setBetaAllowed(beta && updates->flow()->tester());
}

bool Settings::autoUpdate() const
{
    return SelfUpdate::Service::get()->settings()->autoUpdate();
}

void Settings::setAutoUpdate(bool on)
{
    SelfUpdate::Service::get()->settings()->setAutoUpdate(on);
}

double Settings::totalPlayTime() const
{
    InstanceList* instances = APPLICATION->instances();
    return instances ? static_cast<double>(instances->getTotalPlayTime()) : 0;
}

QString Settings::doubleClickAction() const
{
    return value("EditInstanceOnDoubleClick").toBool() ? QStringLiteral("open") : QStringLiteral("play");
}

void Settings::setDoubleClickAction(const QString& action)
{
    put("EditInstanceOnDoubleClick", action == QLatin1String("open"));
}

bool Settings::closeWhenGameStarts() const
{
    return value("CloseAfterLaunch").toBool();
}

void Settings::setCloseWhenGameStarts(bool on)
{
    put("CloseAfterLaunch", on);
}

// ---- Appearance

QString Settings::theme() const
{
    return PortalSettings::cleanTheme(value("PortalTheme").toString());
}

void Settings::setTheme(const QString& theme)
{
    if (theme == QLatin1String("dark") || theme == QLatin1String("light") || theme == QLatin1String("system")) {
        // Light chosen counts for the play statistics.
        if (theme == QLatin1String("light") && this->theme() != theme)
            PortalAccount::PlayLedger::count(QStringLiteral("theme.light"));
        put("PortalTheme", theme);
    }
}

QColor Settings::accent() const
{
    return PortalSettings::cleanAccent(value("PortalAccent").toString());
}

void Settings::setAccent(const QColor& color)
{
    if (color.isValid()) {
        const QString chosen = PortalSettings::cleanAccent(color.name()).name();
        // An accent chosen counts for the play statistics, by its name or as a color of the player's own.
        if (chosen != accent().name())
            PortalAccount::PlayLedger::count(PortalAccount::PlayLedger::accentUse(chosen));
        put("PortalAccent", chosen);
    }
}

int Settings::uiScale() const
{
    // A size saved on a bigger screen, or brought in with a theme, is held to what fits this one.
    return std::min(PortalSettings::cleanScale(value("PortalUiScale").toInt()), largestScale());
}

int Settings::largestUiScale() const
{
    return largestScale();
}

void Settings::setUiScale(int percent)
{
    put("PortalUiScale", PortalSettings::cleanScale(percent));
}

int Settings::appliedUiScale() const
{
    return s_appliedScale > 0 ? s_appliedScale : 100;
}

bool Settings::reduceMotion() const
{
    return value("PortalReduceMotion").toBool();
}

void Settings::setReduceMotion(bool on)
{
    put("PortalReduceMotion", on);
}

bool Settings::snow() const
{
    return value("PortalSnow").toBool();
}

void Settings::setSnow(bool on)
{
    put("PortalSnow", on);
}

bool Settings::controller() const
{
    return value("PortalController").toBool();
}

void Settings::setController(bool on)
{
    put("PortalController", on);
}

QString Settings::libraryView() const
{
    return PortalSettings::cleanLibraryView(value("PortalLibraryView").toString());
}

void Settings::setLibraryView(const QString& view)
{
    if (view == QLatin1String("grid") || view == QLatin1String("compact") || view == QLatin1String("list"))
        put("PortalLibraryView", view);
}

bool Settings::sidebarCollapsed() const
{
    return value("PortalSidebarCollapsed").toBool();
}

void Settings::setSidebarCollapsed(bool on)
{
    put("PortalSidebarCollapsed", on);
}

void Settings::applyLook()
{
    const bool dark = PortalSettings::themeIsDark(theme(), systemDark());
    if (dark == m_dark)
        return;
    m_dark = dark;
    applyWidgetTheme();
    emit changed();
}

// The classic dialogs still use widgets. They get the launcher theme that matches the
// new window, unless the one chosen already does.
void Settings::applyWidgetTheme()
{
    ThemeManager* themes = APPLICATION->themeManager();
    // The classic window has a theme of its own, and its pages follow that.
    if (!themes || !APPLICATION->wantsShell())
        return;
    const QString wanted = PortalSettings::widgetThemeFor(m_dark, value("ApplicationTheme").toString());
    if (wanted.isEmpty() || !themes->isValidApplicationTheme(wanted))
        return;
    put("ApplicationTheme", wanted);
    themes->setApplicationTheme(wanted);
}

// ---- Minecraft

int Settings::memoryMb() const
{
    return value("MaxMemAlloc").toInt();
}

void Settings::setMemoryMb(int mb)
{
    // Never more than the PC has, when the PC says how much that is.
    mb = std::clamp(mb, 512, m_systemMemoryMb > 512 ? m_systemMemoryMb : 1 << 20);
    // The launcher refuses a start whose minimum is above its maximum, so the minimum gives way first.
    if (value("MinMemAlloc").toInt() > mb)
        put("MinMemAlloc", mb);
    put("MemoryByPortal", 0);
    put("MaxMemAlloc", mb);
}

QString Settings::windowMode() const
{
    return value("LaunchMaximized").toBool() ? QStringLiteral("maximized") : QStringLiteral("windowed");
}

void Settings::setWindowMode(const QString& mode)
{
    put("LaunchMaximized", mode == QLatin1String("maximized"));
}

int Settings::windowWidth() const
{
    return value("MinecraftWinWidth").toInt();
}

void Settings::setWindowWidth(int width)
{
    put("MinecraftWinWidth", std::clamp(width, 320, 7680));
}

int Settings::windowHeight() const
{
    return value("MinecraftWinHeight").toInt();
}

void Settings::setWindowHeight(int height)
{
    put("MinecraftWinHeight", std::clamp(height, 240, 4320));
}

bool Settings::javaAutomatic() const
{
    return value("AutomaticJavaSwitch").toBool();
}

void Settings::setJavaAutomatic(bool on)
{
    // The launcher keeps two switches for it: finding the right Java, and downloading it.
    put("AutomaticJavaSwitch", on);
    put("AutomaticJavaDownload", on);
}

QString Settings::javaOverride() const
{
    const QString path = value("JavaPath").toString();
    return path.isEmpty() ? QString() : cleanPath(path);
}

void Settings::setJavaOverride(const QString& path)
{
    put("JavaPath", path.isEmpty() ? QString() : cleanPath(path));
}

void Settings::browseJava()
{
    if (scripted())
        return;
    const QString start = QDir::toNativeSeparators(javaOverride().isEmpty() ? APPLICATION->javaPath() : QFileInfo(javaOverride()).absolutePath());
    const QString file = QFileDialog::getOpenFileName(nullptr, tr("Choose a Java program"), start,
#ifdef Q_OS_WIN
                                                      tr("Java (javaw.exe java.exe)")
#else
                                                      tr("Java (java)")
#endif
    );
    if (!file.isEmpty())
        setJavaOverride(file);
}

QString Settings::consoleMode() const
{
    if (value("ShowConsole").toBool())
        return QStringLiteral("always");
    return value("ShowConsoleOnError").toBool() ? QStringLiteral("crash") : QStringLiteral("never");
}

void Settings::setConsoleMode(const QString& mode)
{
    put("ShowConsole", mode == QLatin1String("always"));
    put("ShowConsoleOnError", mode == QLatin1String("crash"));
}

QVariantList Settings::javaInstalls() const
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_javaStamp != 0 && now - m_javaStamp < 3000)
        return m_javaCache;

    QVariantList list;
    QSet<QString> seen;
    const QString binary =
#ifdef Q_OS_WIN
        QStringLiteral("bin/javaw.exe");
#else
        QStringLiteral("bin/java");
#endif
    auto add = [&](const QString& path, const QString& version, const QString& vendor, bool managed) {
        const QString id = cleanPath(path);
        if (seen.contains(id.toLower()))
            return;
        seen.insert(id.toLower());
        const int major = javaMajor(version);
        list.append(QVariantMap{ { "id", id },
                                 { "name", major > 0 ? tr("Java %1").arg(major) : tr("Java") },
                                 { "version", version },
                                 { "vendor", vendor },
                                 { "managed", managed },
                                 { "path", QDir::toNativeSeparators(id) } });
    };

    // The ones the launcher downloaded: one folder each, with a release file inside.
    const QDir root(APPLICATION->javaPath());
    for (const QFileInfo& entry : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString exe = QDir(entry.absoluteFilePath()).filePath(binary);
        if (!QFileInfo::exists(exe))
            continue;
        QString version;
        QString vendor;
        QFile release(QDir(entry.absoluteFilePath()).filePath(QStringLiteral("release")));
        if (release.open(QIODevice::ReadOnly)) {
            for (const QByteArray& line : release.read(64 * 1024).split('\n')) {
                const QString text = QString::fromUtf8(line).trimmed();
                const QString quoted = text.section(QLatin1Char('='), 1).remove(QLatin1Char('"')).trimmed();
                if (text.startsWith(QLatin1String("JAVA_VERSION=")))
                    version = quoted;
                else if (text.startsWith(QLatin1String("IMPLEMENTOR=")))
                    vendor = quoted;
            }
        }
        add(exe, version, vendor, true);
    }
    // Ones the launcher found on the PC, if it has looked. Looking starts every Java it finds, so it is not done from here.
    if (JavaInstallList* found = APPLICATION->javalist(); found && found->isLoaded()) {
        for (int i = 0; i < found->count(); i++) {
            if (const auto install = std::dynamic_pointer_cast<JavaInstall>(found->at(i)))
                add(install->path, install->id.toString(), QString(), false);
        }
    }
    // What is set now, if it is none of those.
    const QString chosen = javaOverride();
    if (!chosen.isEmpty())
        add(chosen, value("JavaVersion").toString(), value("JavaVendor").toString(), false);

    std::stable_sort(list.begin(), list.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value("managed").toBool() && !b.toMap().value("managed").toBool();
    });
    m_javaCache = list;
    m_javaStamp = now;
    return list;
}

// ---- Sharing and privacy

bool Settings::discordPresence() const
{
    return value("DiscordPresenceEnabled").toBool();
}

void Settings::setDiscordPresence(bool on)
{
    put("DiscordPresenceEnabled", on);
}

QString Settings::discordApplicationId() const
{
    return value("DiscordClientId").toString();
}

void Settings::setDiscordApplicationId(const QString& id)
{
    put("DiscordClientId", id.trimmed());
}

QString Settings::discordDetail() const
{
    return value("DiscordDetail").toString() == QLatin1String("minecraft") ? QStringLiteral("minecraft") : QStringLiteral("pack");
}

void Settings::setDiscordDetail(const QString& detail)
{
    if (detail == QLatin1String("pack") || detail == QLatin1String("minecraft"))
        put("DiscordDetail", detail);
}

// What friends on Modrinth are told: the name of the instance being played, or nothing.
bool Settings::showPlaying() const
{
    return value("ShowWhatIPlay").toBool();
}

void Settings::setShowPlaying(bool on)
{
    put("ShowWhatIPlay", on);
}

// Friends who were let into the world hear which mods it runs.
bool Settings::tellWorldMods() const
{
    return value("TellFriendsMods").toBool();
}

void Settings::setTellWorldMods(bool on)
{
    put("TellFriendsMods", on);
}

// Friends see which public server is being played on.
bool Settings::followServers() const
{
    return value("FriendsFollowServers").toBool();
}

void Settings::setFollowServers(bool on)
{
    put("FriendsFollowServers", on);
}

bool Settings::optimizeResourcePacks() const
{
    return value("OptimizeSharedPacks").toBool();
}

void Settings::setOptimizeResourcePacks(bool on)
{
    put("OptimizeSharedPacks", on);
}

// ---- Advanced settings

bool Settings::advanced() const
{
    return value("PortalAdvancedSettings").toBool();
}

void Settings::setAdvanced(bool on)
{
    if (on == advanced())
        return;
    put("PortalAdvancedSettings", on);
    emit advancedChanged();
}

QObject* Settings::more() const
{
    return m_more;
}

QObject* Settings::discord() const
{
    return m_discord;
}

// ---- Defaults

QStringList Settings::changedKeys() const
{
    QStringList keys;
    for (const QString& key : kStored) {
        const QVariant now = property(key.toUtf8().constData());
        const QVariant def = m_defaults.value(key);
        const bool same = key == QLatin1String("accent") ? now.value<QColor>() == PortalSettings::cleanAccent(def.toString()) : now == def;
        if (!same)
            keys.append(key);
    }
    return keys;
}

bool Settings::isChanged(const QString& key) const
{
    return changedKeys().contains(key);
}

void Settings::reset(const QString& key)
{
    if (!m_defaults.contains(key))
        return;
    QVariant def = m_defaults.value(key);
    if (key == QLatin1String("accent"))
        def = QVariant::fromValue(PortalSettings::cleanAccent(def.toString()));
    setProperty(key.toUtf8().constData(), def);
}

QVariantMap Settings::has() const
{
    SelfUpdate::Service* service = SelfUpdate::Service::get();
    const bool updates = service->offered();
    // Only PortalUpdate.exe's way fetches in the background: the old updater fetches once it is asked.
    const bool helper = updates && service->flow()->way() == SelfUpdate::Flow::Way::Helper;
    return QVariantMap{ { "updates", updates },
                        { "updateAuto", helper },
                        { "updateInstaller", service && service->hasInstaller() },
                        { "uiScale", true },
                        { "doubleClick", kLibraryReadsSettings },
                        { "libraryView", kLibraryReadsSettings },
                        // The launcher has no setting for any of these.
                        { "fullscreen", false },
                        { "libraryCovers", false },
                        { "cardSize", false },
                        { "discordDetail", true },
                        { "showOnline", false },
                        { "showLibrary", false },
                        { "backupKeep", false },
                        // Descriptions in a browser, or as text where the system does not let one shut its pages in (main.cpp).
                        { "webPages", !qEnvironmentVariableIsSet("PORTAL_PLAIN_DESCRIPTIONS") },
                        { "shrinkPacks", PackSquash::isAvailable() },
                        // Linux: what the game can be started with only when it is installed.
                        { "gameMode", APPLICATION->capabilities().testFlag(Application::SupportsGameMode) },
                        { "mangoHud", APPLICATION->capabilities().testFlag(Application::SupportsMangoHud) },
                        { "sync", syncAvailable() } };
}

bool Settings::syncAvailable() const
{
    return qmlTypeId("Portal.Backend", 1, 0, "SettingsSync") >= 0;
}

QVariantList Settings::accentChoices() const
{
    // Tuned for dark text on top and the obsidian surfaces around them.
    return QVariantList{ QVariantMap{ { "key", "portal" }, { "name", tr("Portal violet") }, { "color", "#b46cff" } },
                         QVariantMap{ { "key", "cherry" }, { "name", tr("Cherry") }, { "color", "#ff7fa8" } },
                         QVariantMap{ { "key", "copper" }, { "name", tr("Copper") }, { "color", "#ff9a57" } },
                         QVariantMap{ { "key", "glowstone" }, { "name", tr("Glowstone") }, { "color", "#f2c14e" } },
                         QVariantMap{ { "key", "prismarine" }, { "name", tr("Prismarine") }, { "color", "#49d6bd" } },
                         QVariantMap{ { "key", "diamond" }, { "name", tr("Diamond") }, { "color", "#5ccbf5" } },
                         QVariantMap{ { "key", "lapis" }, { "name", tr("Lapis") }, { "color", "#8198ff" } } };
}

int Settings::defaultMemoryMb() const
{
    return m_defaults.value("memoryMb").toInt();
}

int Settings::recommendedMinMb() const
{
    return PortalSettings::memoryAdvice(m_systemMemoryMb).minMb;
}

int Settings::recommendedMaxMb() const
{
    return PortalSettings::memoryAdvice(m_systemMemoryMb).maxMb;
}

int Settings::memoryFloorMb() const
{
    return PortalSettings::memoryAdvice(m_systemMemoryMb).floorMb;
}

int Settings::memoryCeilingMb() const
{
    return PortalSettings::memoryAdvice(m_systemMemoryMb).ceilingMb;
}

// ---- Overrides

QVariantMap Settings::overrides() const
{
    if (m_overridesFresh)
        return m_overrides;

    QVariantList memory;
    QVariantList window;
    QVariantList java;
    // The plain settings an instance can take over: every one behind a switch whose key the launcher has too.
    QList<const PortalSettings::CatalogEntry*> plain;
    for (const PortalSettings::CatalogEntry& one : PortalSettings::instanceCatalog()) {
        if (*one.gate && PortalSettings::findEntry(PortalSettings::launcherCatalog(), QString::fromLatin1(one.key)) && onThisPlatform(one))
            plain.append(&one);
    }
    QHash<QString, QVariantList> more;
    for (const InstanceItem* item : m_library->instances()) {
        BaseInstance* instance = item->instance();
        if (!instance)
            continue;
        SettingsObject* s = instance->settings();
        // The list is wrong again once one of these changes, wherever that is done.
        connect(s, &SettingsObject::SettingChanged, this, &Settings::noteOverride, Qt::UniqueConnection);
        connect(s, &SettingsObject::settingReset, this, &Settings::noteOverride, Qt::UniqueConnection);
        auto on = [s](const char* flag) { return s->contains(QString::fromLatin1(flag)) && s->get(QString::fromLatin1(flag)).toBool(); };
        auto entry = [item](const QString& text) {
            return QVariantMap{ { "instanceId", item->instanceId() }, { "name", item->name() }, { "value", text } };
        };
        const PortalSettings::InheritStore store = inheritStore(s);
        auto own = [&store](const char* key) {
            const InstanceRow row = instanceRow(QString::fromLatin1(key));
            return PortalSettings::isOwn(store, row.gate, row.ids);
        };
        for (const PortalSettings::CatalogEntry* one : plain) {
            const QString id = QString::fromLatin1(one->id);
            if (PortalSettings::isOwn(store, QString::fromLatin1(one->gate), { id }))
                more[QString::fromLatin1(one->key)].append(entry(plainText(*one, s->get(id))));
        }
        if (own("memoryMb"))
            memory.append(entry(memoryText(s->get("MaxMemAlloc").toInt())));
        if (own("windowMode"))
            window.append(entry(s->get("LaunchMaximized").toBool() ? tr("Maximized")
                                                                    : tr("%1 x %2").arg(s->get("MinecraftWinWidth").toInt()).arg(s->get("MinecraftWinHeight").toInt())));
        // The switch alone does not say it: the Java check sits behind it too.
        if (on("OverrideJavaLocation") && !on("AutomaticJava"))
            java.append(entry(tr("Java chosen by hand")));
    }
    m_overrides.clear();
    if (!memory.isEmpty())
        m_overrides.insert("memoryMb", memory);
    if (!window.isEmpty())
        m_overrides.insert("windowMode", window);
    if (!java.isEmpty())
        m_overrides.insert("javaAutomatic", java);
    for (auto it = more.constBegin(); it != more.constEnd(); ++it)
        m_overrides.insert(it.key(), it.value());
    m_overridesFresh = true;
    return m_overrides;
}

QVariantList Settings::overridesFor(const QString& key) const
{
    return overrides().value(key).toList();
}

// Puts every instance back on the launcher's value for one row, and leaves what else it set behind
// the same switch alone. What they had is kept, so the Undo that follows can hand it back.
void Settings::clearOverrides(const QString& key)
{
    const InstanceRow row = instanceRow(key);
    if (row.gate.isEmpty())
        return;
    const QString automaticJava = QStringLiteral("AutomaticJava");
    const QStringList ids = PortalSettings::gateIds(PortalSettings::instanceCatalog(), row.gate);
    QList<Cleared> cleared;
    for (const QVariant& listed : overridesFor(key)) {
        const QString instanceId = listed.toMap().value("instanceId").toString();
        auto* item = m_library->itemFor(instanceId);
        if (!item || !item->instance())
            continue;
        SettingsObject* s = item->instance()->settings();
        const PortalSettings::InheritStore store = inheritStore(s);
        Cleared was{ instanceId, {} };
        for (const QString& id : ids)
            was.values.insert(id, PortalSettings::isOwn(store, row.gate, { id }) ? s->get(id) : QVariant());
        was.values.insert(row.gate, true);
        if (key == QLatin1String("javaAutomatic")) {
            // Chosen by hand stays that, also when it is the launcher's own Java.
            was.values.insert(row.ids.constFirst(), s->get(row.ids.constFirst()));
            was.values.insert(automaticJava, s->get(automaticJava));
            s->set(automaticJava, true);
        }
        cleared.append(was);
        PortalSettings::resetOwn(store, row.gate, ids, row.ids);
        // A game refuses to start with more memory at first than at most.
        const QString least = QStringLiteral("MinMemAlloc");
        const int most = s->get(QStringLiteral("MaxMemAlloc")).toInt();
        if (key == QLatin1String("memoryMb") && PortalSettings::isOwn(store, row.gate, { least }) && s->get(least).toInt() > most)
            PortalSettings::setOwn(store, row.gate, ids, least, most);
    }
    m_cleared.clear();
    m_cleared.insert(key, cleared);
    m_overridesFresh = false;
    emit overridesChanged();
}

// Gives instances back what the last clearing took from them.
void Settings::setOverrides(const QVariantMap& map)
{
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        for (const Cleared& was : m_cleared.take(it.key())) {
            auto* item = m_library->itemFor(was.instanceId);
            if (!item || !item->instance())
                continue;
            SettingsObject* s = item->instance()->settings();
            for (auto value = was.values.constBegin(); value != was.values.constEnd(); ++value) {
                if (value.value().isValid())
                    s->set(value.key(), value.value());
                else
                    s->reset(value.key());
            }
        }
    }
    m_overridesFresh = false;
    emit overridesChanged();
}

void Settings::noteOverride(const Setting& changed)
{
    if (countsForOverrides(changed.id())) {
        m_overridesFresh = false;
        m_overridesTimer->start();
    }
}

// ---- Instance folders

QStringList Settings::additionalFolders() const
{
    QStringList list = InstanceDirList::read(value("AdditionalInstanceDirs"));
    list.removeAll(QString());
    return list;
}

// What the folders hold and the drives they are on is found on a worker thread: making
// a path canonical and asking a drive for its space both go to the disk, and with a
// thousand instances that was seconds of frozen window on every change to the library.
void Settings::countFolders()
{
    m_folderTimer->stop();
    const QStringList dirs = APPLICATION->instances()->instanceDirs();
    // While the main folder is not there the first of these is only another one.
    const bool mainFirst = !APPLICATION->instances()->primaryDir().isEmpty();

    // Until the count is back the list is the new one with what was known before.
    QHash<QString, QVariantMap> before;
    for (const QVariant& value : std::as_const(m_folders))
        before.insert(PortalPerf::folderKey(value.toMap().value("path").toString()), value.toMap());
    QVariantList quick;
    for (int i = 0; i < dirs.size(); i++) {
        QVariantMap folder = before.value(PortalPerf::folderKey(dirs.at(i)));
        folder["path"] = QDir::toNativeSeparators(dirs.at(i));
        folder["primary"] = mainFirst && i == 0;
        if (!folder.contains("instanceCount"))
            folder["instanceCount"] = 0;
        quick.append(folder);
    }
    if (quick != m_folders) {
        m_folders = quick;
        emit foldersChanged();
    }

    if (m_countingFolders) {
        m_countFoldersAgain = true;
        return;
    }
    m_countingFolders = true;
    QStringList parents;
    parents.reserve(m_library->instances().size());
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance())
            parents.append(QFileInfo(item->instance()->instanceRoot()).absolutePath());
    }
    QPointer<Settings> self(this);
    (void)QtConcurrent::run([self, dirs, parents, mainFirst] {
        const QList<int> counts = PortalPerf::countByFolder(dirs, parents, [](const QString& path) {
            const QString canonical = QDir(path).canonicalPath();
            return canonical.isEmpty() ? cleanPath(path) : canonical;
        });
        QVariantList folders;
        for (int i = 0; i < dirs.size(); i++) {
            const PortalSettings::DriveInfo drive = PortalSettings::driveOf(dirs.at(i));
            folders.append(QVariantMap{ { "path", QDir::toNativeSeparators(dirs.at(i)) },
                                        { "drive", drive.drive },
                                        { "primary", mainFirst && i == 0 },
                                        { "instanceCount", counts.value(i) },
                                        { "syncedBy", CloudFolders::look(dirs.at(i)) },
                                        { "freeBytes", static_cast<double>(drive.freeBytes) },
                                        { "totalBytes", static_cast<double>(drive.totalBytes) } });
        }
        if (QCoreApplication* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(
                app,
                [self, folders] {
                    if (self)
                        self->foldersCounted(folders);
                },
                Qt::QueuedConnection);
        }
    });
}

void Settings::foldersCounted(const QVariantList& folders)
{
    m_countingFolders = false;
    if (std::exchange(m_countFoldersAgain, false)) {
        countFolders();
        return;
    }
    if (folders == m_folders)
        return;
    m_folders = folders;
    emit foldersChanged();
}

QVariantList Settings::instanceFolders() const
{
    // The sizes are the storage report's. They are read once per change of either list.
    if (m_foldersShownFresh)
        return m_foldersShown;
    QVariantList list = m_folders;
    for (QVariant& value : list) {
        QVariantMap folder = value.toMap();
        folder["bytes"] = m_folderBytes ? m_folderBytes(folder.value("path").toString()) : 0.0;
        value = folder;
    }
    m_foldersShown = list;
    m_foldersShownFresh = true;
    return list;
}

// Changing the folders makes the launcher read every instance again, which it cannot do under a running game.
bool Settings::foldersLocked()
{
    if (!m_library->running().isEmpty()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("The instance folders cannot change while a game is running."));
        return true;
    }
    if (const Activity* activity = Activity::current(); activity && activity->busy() > 0) {
        m_app->toast(QStringLiteral("info"), tr("Portal is still busy"), tr("Let the downloads finish, then change the folders."));
        return true;
    }
    return false;
}

bool Settings::addInstanceFolderPath(const QString& path)
{
    if (foldersLocked())
        return false;
    const QString cooked = FS::NormalizePath(QDir::fromNativeSeparators(path));
    if (cooked.isEmpty() || !QDir(cooked).exists()) {
        m_app->toast(QStringLiteral("warning"), tr("That folder does not exist"), QString());
        return false;
    }
    const QStringList current = APPLICATION->instances()->instanceDirs();
    for (const QString& dir : current) {
        if (samePath(dir, cooked)) {
            m_app->toast(QStringLiteral("info"), tr("That folder is already in the list"), QString());
            return false;
        }
    }
    // Java cannot start a game from a path with a "!" in it; the classic settings warn the same way.
    if (FS::checkProblemticPathJava(QDir(cooked))) {
        m_app->toast(QStringLiteral("warning"), tr("Java cannot start games from this folder"), tr("Its path has a \"!\" in it. Pick a folder without one."));
        return false;
    }
    QStringList extra = additionalFolders();
    extra.append(cooked);
    put("AdditionalInstanceDirs", Json::fromStringList(extra));
    emit instanceFolderAdded(QDir::toNativeSeparators(cooked));
    return true;
}

void Settings::addInstanceFolder()
{
    if (scripted() || foldersLocked())
        return;
    const QString dir = QFileDialog::getExistingDirectory(nullptr, tr("Instance folder"), APPLICATION->instances()->primaryDir());
    if (!dir.isEmpty())
        addInstanceFolderPath(dir);
}

bool Settings::removeInstanceFolder(const QString& path)
{
    // The main one is where new instances go; it stays until another takes over. While it is not there it is not in the list.
    const QString mainDir = APPLICATION->instances()->primaryDir();
    if ((!mainDir.isEmpty() && samePath(mainDir, path)) || foldersLocked())
        return false;
    QStringList extra = additionalFolders();
    const qsizetype before = extra.size();
    extra.removeIf([&path](const QString& dir) { return samePath(dir, path); });
    if (extra.size() == before)
        return false;
    put("AdditionalInstanceDirs", Json::fromStringList(extra));
    return true;
}

void Settings::restoreInstanceFolder(const QVariantMap& folder, int index)
{
    const QString path = folder.value("path").toString();
    if (path.isEmpty() || foldersLocked())
        return;
    QStringList extra = additionalFolders();
    const bool there = std::any_of(extra.begin(), extra.end(), [&path](const QString& dir) { return samePath(dir, path); });
    if (there)
        return;
    // The list on screen counts the default folder first, while it is there.
    const int at = APPLICATION->instances()->primaryDir().isEmpty() ? index : index - 1;
    extra.insert(std::clamp(at, 0, static_cast<int>(extra.size())), cleanPath(path));
    put("AdditionalInstanceDirs", Json::fromStringList(extra));
}

void Settings::setPrimaryFolder(const QString& path)
{
    // One that is not there now (its drive is not connected) can be replaced too, and stays in the list.
    const QString missing = APPLICATION->instances()->missingMainDir();
    const QString before = missing.isEmpty() ? APPLICATION->instances()->primaryDir() : missing;
    if (before.isEmpty() || samePath(before, path) || foldersLocked())
        return;
    const QString cooked = cleanPath(path);
    // Three steps, so that no moment of this has a folder missing from the list: the old default
    // joins the extra folders, the new one becomes the default, and then leaves the extras.
    QStringList extra = additionalFolders();
    extra.append(before);
    put("AdditionalInstanceDirs", Json::fromStringList(extra));
    put("InstanceDir", cooked);
    extra.removeIf([&cooked](const QString& dir) { return samePath(dir, cooked); });
    put("AdditionalInstanceDirs", Json::fromStringList(extra));
}

// ---- Updates
// The service does the work (updater/SelfUpdateService); these are the names the page had before.

QString Settings::updateState() const
{
    return SelfUpdate::Service::get()->flow()->stateName();
}

QString Settings::updateVersion() const
{
    return SelfUpdate::Service::get()->flow()->release().version;
}

QString Settings::updateSummary() const
{
    return SelfUpdate::summaryOf(SelfUpdate::Service::get()->flow()->release().notes);
}

QString Settings::updateError() const
{
    return SelfUpdate::Service::get()->flow()->error();
}

double Settings::lastUpdateCheck() const
{
    return static_cast<double>(SelfUpdate::Service::get()->flow()->lastCheck()) * 1000.0;
}

void Settings::checkForUpdatesInBackground()
{
    // The classic updater's daily look, while this window is up: Portal's own update service already looks on
    // its own schedule (every few hours, shared with the installer), so there is nothing more to start here.
}

void Settings::checkForUpdates()
{
    SelfUpdate::Service::get()->flow()->check(true);
}

void Settings::installUpdate()
{
    SelfUpdate::Flow* flow = SelfUpdate::Service::get()->flow();
    if (flow->state() == SelfUpdate::Flow::State::Ready)
        flow->restartNow();
    else
        flow->fetch();
}

// Starts the launcher again. The new one waits until this one has left, so the check for a second copy does not hand
// the start back to a process that is closing.
void Settings::restart()
{
    if (scripted()) {
        qInfo() << "Scripted run, not restarting";
        return;
    }
    if (!APPLICATION->updatesAreAllowed()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("Portal cannot restart while a game is running."));
        return;
    }
    // Closing the window asks about these; a restart would drop them without a word.
    if (const Activity* activity = Activity::current(); activity && activity->busy() > 0) {
        m_app->toast(QStringLiteral("info"), tr("Portal is still busy"), tr("Let the downloads finish, then restart."));
        return;
    }
    const QStringList arguments = Restart::arguments(QCoreApplication::arguments(), APPLICATION->dataRoot(), QCoreApplication::applicationPid());
    if (!QProcess::startDetached(Restart::program(), arguments)) {
        m_app->toast(QStringLiteral("error"), tr("Portal could not restart"), tr("Close it and open it again to use the new settings."));
        return;
    }
    // A turn later: leaving takes the window down, and this was called from inside it.
    QTimer::singleShot(0, qApp, [] { QCoreApplication::quit(); });
}

// ---- About

QString Settings::buildCommit() const
{
    return BuildConfig.GIT_COMMIT.left(7);
}

QString Settings::buildDate() const
{
    return BuildConfig.BUILD_DATE;
}

QString Settings::qtVersion() const
{
    return QString::fromLatin1(qVersion());
}

QString Settings::platformName() const
{
    return QStringLiteral("%1, %2").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture());
}

QString Settings::channelName() const
{
    return BuildConfig.VERSION_CHANNEL;
}

QString Settings::copyright() const
{
    return BuildConfig.LAUNCHER_COPYRIGHT;
}

QVariantList Settings::credits() const
{
    QVariantList list;
    auto add = [&list](const QString& name, const QString& detail, const QString& license) {
        list.append(QVariantMap{ { "name", name }, { "detail", detail }, { "license", license } });
    };
    // What Portal is built from, with the license each is used under.
    add(QStringLiteral("Prism Launcher"), tr("The launcher Portal is built on"), QStringLiteral("GPL-3.0"));
    add(QStringLiteral("MultiMC"), tr("Where Prism Launcher began"), QStringLiteral("Apache-2.0"));
    add(QStringLiteral("Qt"), tr("Interface toolkit"), QStringLiteral("LGPL-3.0"));
    add(QStringLiteral("Inter, Anton, JetBrains Mono"), tr("Typefaces"), QStringLiteral("OFL-1.1"));
    add(QStringLiteral("Lucide"), tr("Icons"), QStringLiteral("ISC"));

    // The people, from the document the classic About dialog shows.
    QFile file(QStringLiteral(":/documents/credits.html"));
    if (file.open(QIODevice::ReadOnly)) {
        const QString html = QString::fromUtf8(file.readAll())
                                 .arg(BuildConfig.LAUNCHER_DISPLAYNAME, tr("Prism Launcher Developers"), tr("MultiMC Developers"), tr("With special thanks to"));
        for (const PortalSettings::CreditSection& section : PortalSettings::parseCredits(html))
            add(section.title, section.names.join(QStringLiteral(", ")), QString());
    }
    return list;
}

QString Settings::licenseText() const
{
    QFile file(QStringLiteral(":/documents/COPYING.md"));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

QVariantMap Settings::paneIndex(const QStringList& urls) const
{
    QVariantMap out;
    for (const QString& url : urls) {
        const QUrl where(url);
        // A qrc url reads through the resource system, a file url (QML from source) from disk.
        const QString path = where.scheme() == QLatin1String("qrc") ? QLatin1Char(':') + where.path() : where.toLocalFile();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const auto index = PortalSettings::indexPane(QString::fromUtf8(file.readAll()));
        out.insert(url, QVariantMap{ { "text", index.text }, { "keys", index.keys } });
    }
    return out;
}

QStringList Settings::searchWords(const QString& query) const
{
    return PortalSettings::searchWords(query);
}

const QList<Settings::IndexRow>& Settings::searchIndex(const QVariantList& sections) const
{
    QStringList urls;
    for (const QVariant& value : sections)
        urls.append(value.toMap().value("url").toString());
    // The pane files do not change while the launcher runs; they are read again only for another set of them,
    // or in another language.
    if (urls == m_searchUrls)
        return m_searchIndex;
    m_searchUrls = urls;
    m_searchIndex.clear();
    // What the catalogs call advanced, for rows that do not say so themselves.
    QSet<QString> advancedKeys;
    const QVariantMap levels = m_more->levels();
    for (auto it = levels.constBegin(); it != levels.constEnd(); ++it) {
        if (it.value().toString() == QLatin1String("advanced"))
            advancedKeys.insert(it.key());
    }
    for (const QVariant& value : sections) {
        const QVariantMap section = value.toMap();
        const QUrl where(section.value("url").toString());
        const QString path = where.scheme() == QLatin1String("qrc") ? QLatin1Char(':') + where.path() : where.toLocalFile();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        // Translations go by the name of the file.
        const QByteArray context = QFileInfo(path).completeBaseName().toUtf8();
        const auto translate = [&context](const QString& text) {
            return text.isEmpty() ? text : QCoreApplication::translate(context.constData(), text.toUtf8().constData());
        };
        for (PortalSettings::SearchRow row : PortalSettings::paneRows(QString::fromUtf8(file.readAll()), PortalSettings::thisSystem(), translate)) {
            row.advanced = row.advanced || std::any_of(row.keys.begin(), row.keys.end(), [&](const QString& key) { return advancedKeys.contains(key); });
            m_searchIndex.append({ section.value("key").toString(), section.value("title").toString(), row });
        }
    }
    return m_searchIndex;
}

// Whether the row is on its page now: a result that leads to nothing is none.
bool Settings::canFind(const PortalSettings::SearchRow& row)
{
    if (row.needs == QLatin1String("ended"))
        return SharedWorlds::anyEnded();
    return row.needs != QLatin1String("drive") || SharedWorlds::driveOffered();
}

QVariantList Settings::searchRows(const QVariantList& sections) const
{
    QVariantList out;
    for (const IndexRow& one : searchIndex(sections)) {
        if (!canFind(one.row))
            continue;
        out.append(QVariantMap{ { "answers", one.row.answers },
                                { "label", one.row.label },
                                { "description", one.row.description },
                                // A guide in English calls it by its English name.
                                { "keywords", QString(one.row.keywords + QLatin1Char(' ') + one.row.written).trimmed() },
                                { "group", one.row.group },
                                { "section", one.section },
                                { "sectionKey", one.sectionKey },
                                { "advanced", one.row.advanced } });
    }
    return out;
}

const PortalSettings::RankQuery& Settings::rankQueryFor(const QString& query) const
{
    // Every row asks with the same words for each letter typed; they are read once.
    if (!m_rankQueryRead || m_rankQuery.typed != query) {
        m_rankQuery = PortalSettings::rankQuery(query);
        m_rankQueryRead = true;
    }
    return m_rankQuery;
}

double Settings::searchScore(const QString& answers, const QString& label, const QString& keywords, const QString& group, const QString& description,
                             const QString& query, bool slips) const
{
    return PortalSettings::rankScore({ answers, label, keywords, group, description }, rankQueryFor(query), slips);
}

QVariantMap Settings::searchRank(const QVariantList& sections, const QString& query) const
{
    const PortalSettings::RankQuery& asked = rankQueryFor(query);
    QVariantMap scores;
    double best = 0;
    const IndexRow* top = nullptr;
    for (const IndexRow& one : searchIndex(sections)) {
        if (!canFind(one.row))
            continue;
        const auto& row = one.row;
        const double score = PortalSettings::rankScore({ row.answers, row.label, row.keywords, row.group, row.description }, asked);
        if (score > scores.value(one.sectionKey).toDouble())
            scores.insert(one.sectionKey, score);
        if (score > best) {
            best = score;
            top = &one;
        }
    }
    QVariantMap out{ { "sections", scores }, { "best", best } };
    if (top)
        out.insert("top", QVariantMap{ { "label", top->row.label }, { "sectionKey", top->sectionKey } });
    if (best > 0 || asked.isEmpty())
        return out;

    // Nothing answers every word: the row that answers the most of them, or the name a word is
    // closest to by its letters, is offered instead.
    const IndexRow* nearest = nullptr;
    double nearestScore = 0;
    for (const IndexRow& one : m_searchIndex) {
        if (!canFind(one.row))
            continue;
        const auto& row = one.row;
        double score = 0;
        for (const QString& word : asked.words) {
            PortalSettings::RankQuery single;
            single.typed = word;
            single.words = { word };
            score += PortalSettings::rankScore({ row.answers, row.label, row.keywords, row.group, row.description }, single);
        }
        if (score <= 0) {
            // Two letters off a word of the name, for a long enough word.
            for (const QString& word : asked.words) {
                if (word.size() < 5)
                    continue;
                for (const QString& part : PortalSettings::plainWords(row.label)) {
                    if (part.size() >= 4 && PortalSettings::editDistance(word, part) <= 2)
                        score = std::max(score, 10.0);
                }
            }
        }
        if (score > nearestScore) {
            nearestScore = score;
            nearest = &one;
        }
    }
    if (nearest)
        out.insert("nearest", QVariantMap{ { "label", nearest->row.label }, { "sectionKey", nearest->sectionKey }, { "section", nearest->section } });
    return out;
}

void Settings::placeBefore(QQuickItem* item, QQuickItem* sibling) const
{
    if (item && sibling && item != sibling && item->parentItem() && item->parentItem() == sibling->parentItem())
        item->stackBefore(sibling);
}

QVariantList Settings::links() const
{
    QVariantList list;
    auto add = [&list](const QString& key, const QString& url) {
        if (!url.isEmpty())
            list.append(QVariantMap{ { "key", key }, { "url", url } });
    };
    add(QStringLiteral("site"), QStringLiteral("https://portallauncher.com"));
    add(QStringLiteral("docs"), BuildConfig.WIKI_URL);
    add(QStringLiteral("discord"), BuildConfig.DISCORD_URL);
    add(QStringLiteral("source"), BuildConfig.LAUNCHER_GIT);
    add(QStringLiteral("issues"), BuildConfig.BUG_TRACKER_URL);
    return list;
}

}  // namespace Portal
