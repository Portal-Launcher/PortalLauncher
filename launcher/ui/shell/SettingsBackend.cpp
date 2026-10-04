// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsBackend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QQmlEngine>
#include <QSet>
#include <QSettings>
#include <QStyleHints>
#include <QSysInfo>
#include <QtQml/qqml.h>

#include <algorithm>
#include <private/qhighdpiscaling_p.h>

#include "Application.h"
#include "BaseInstance.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "HardwareInfo.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "portalsettings/CreditsParser.h"
#include "portalsettings/DiskScan.h"
#include "portalsettings/MemoryAdvice.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "translations/TranslationsModel.h"
#include "ui/themes/ThemeManager.h"
#include "updater/ExternalUpdater.h"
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

// A scripted run must not open dialogs, start programs or restart anything.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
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
                               "ModrinthPresenceEnabled",
                               "OptimizeSharedPacks",
                               "InstanceDir",
                               "AdditionalInstanceDirs",
                               "ApplicationTheme" };

// The properties that have a stored value; the others keep theirs for the run only.
const QStringList kStored = { "language",       "updateChannel", "checkUpdatesOnStart",  "doubleClickAction", "closeWhenGameStarts",
                              "theme",          "accent",        "uiScale",              "reduceMotion",      "libraryView",
                              "sidebarCollapsed", "memoryMb",    "windowMode",           "windowWidth",       "windowHeight",
                              "javaAutomatic",  "javaOverride",  "consoleMode",          "discordPresence",   "discordApplicationId",
                              "showOnline",     "optimizeResourcePacks" };

bool samePath(const QString& a, const QString& b)
{
    const QString left = QDir::cleanPath(QDir::fromNativeSeparators(a));
    const QString right = QDir::cleanPath(QDir::fromNativeSeparators(b));
#ifdef Q_OS_WIN
    return left.compare(right, Qt::CaseInsensitive) == 0;
#else
    return left == right;
#endif
}

QString memoryText(int mb)
{
    const double gb = mb / 1024.0;
    return QObject::tr("%1 GB").arg(gb, 0, 'f', qAbs(gb - qRound(gb)) < 0.01 ? 0 : 1);
}

// "21.0.8" or "1.8.0_462" to a major version people say aloud: 21, 8.
int javaMajor(const QString& version)
{
    const QStringList parts = version.split(QRegularExpression(QStringLiteral("[._-]")));
    int major = parts.value(0).toInt();
    if (major == 1)
        major = parts.value(1).toInt();
    return major;
}

}  // namespace

Settings::Settings(App* app, Library* library, QObject* parent) : QObject(parent), m_app(app), m_library(library)
{
    initDocuments();
    m_systemMemoryMb = static_cast<int>(HardwareInfo::totalRamMiB());
    registerKeys();
    watchKeys();

    // The look follows Windows while the theme is "system".
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { applyLook(); });
    // A language that finishes downloading installs itself; the window has to hear about it too.
    qApp->installEventFilter(this);
    if (TranslationsModel* model = APPLICATION->translations()) {
        connect(model, &QAbstractItemModel::modelReset, this, &Settings::languagesChanged);
        connect(model, &QAbstractItemModel::rowsInserted, this, &Settings::languagesChanged);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &Settings::languagesChanged);
    }
    connect(m_library, &Library::changed, this, [this] {
        m_overridesFresh = false;
        emit overridesChanged();
        emit foldersChanged();
    });

    // The saved interface size has to be in place before the first window is made.
    m_appliedScale = uiScale();
    if (m_appliedScale != 100)
        QHighDpiScaling::setGlobalFactor(m_appliedScale / 100.0);
    m_dark = theme() == QLatin1String("system") ? QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light : theme() == QLatin1String("dark");
    applyWidgetTheme(m_dark);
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
    s->getOrRegisterSetting("PortalAccent", QStringLiteral("#b46cff"));
    s->getOrRegisterSetting("PortalUiScale", 100);
    s->getOrRegisterSetting("PortalReduceMotion", false);
    s->getOrRegisterSetting("PortalLibraryView", QStringLiteral("grid"));
    s->getOrRegisterSetting("PortalSidebarCollapsed", false);

    auto def = [this](const char* id) { return setting(QString::fromLatin1(id)) ? setting(QString::fromLatin1(id))->defValue() : QVariant(); };
    m_defaults = QVariantMap{ { "language", QStringLiteral("en_US") },
                              { "updateChannel", QStringLiteral("stable") },
                              { "checkUpdatesOnStart", true },
                              { "doubleClickAction", def("EditInstanceOnDoubleClick").toBool() ? QStringLiteral("open") : QStringLiteral("play") },
                              { "closeWhenGameStarts", def("CloseAfterLaunch").toBool() },
                              { "theme", QStringLiteral("dark") },
                              { "accent", QStringLiteral("#b46cff") },
                              { "uiScale", 100 },
                              { "reduceMotion", false },
                              { "libraryView", QStringLiteral("grid") },
                              { "libraryCovers", true },
                              { "cardSize", QStringLiteral("medium") },
                              { "sidebarCollapsed", false },
                              { "memoryMb", def("MaxMemAlloc").toInt() },
                              { "windowMode", def("LaunchMaximized").toBool() ? QStringLiteral("maximized") : QStringLiteral("windowed") },
                              { "windowWidth", def("MinecraftWinWidth").toInt() },
                              { "windowHeight", def("MinecraftWinHeight").toInt() },
                              { "javaAutomatic", def("AutomaticJavaDownload").toBool() },
                              { "javaOverride", QString() },
                              { "consoleMode", QStringLiteral("crash") },
                              { "discordPresence", def("DiscordPresenceEnabled").toBool() },
                              { "discordApplicationId", QString() },
                              { "discordDetail", QStringLiteral("pack") },
                              { "showOnline", def("ModrinthPresenceEnabled").toBool() },
                              { "showPlaying", true },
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
        emit foldersChanged();
    if (id == QLatin1String("JavaPath"))
        m_javaStamp = 0;
    emit changed();
}

// ---- General

QString Settings::language() const
{
    const QString saved = value("Language").toString();
    if (!saved.isEmpty())
        return saved;
    return APPLICATION->translations() ? APPLICATION->translations()->selectedLanguage() : QStringLiteral("en_US");
}

void Settings::setLanguage(const QString& code)
{
    TranslationsModel* model = APPLICATION->translations();
    if (!model || code.isEmpty() || code == language())
        return;
    bool known = false;
    for (const QVariant& entry : languages())
        known = known || entry.toMap().value("code").toString() == code;
    if (!known)
        return;
    // The same steps as the classic language page: use what is on disk now, fetch what is
    // out of date, and remember the choice.
    model->selectLanguage(code);
    model->updateLanguage(code);
    put("Language", code);
    retranslate();
}

void Settings::retranslate()
{
    if (m_engine)
        m_engine->retranslate();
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
    for (int row = 0; row < model->rowCount(); row++) {
        const QModelIndex index = model->index(row, 0);
        list.append(QVariantMap{ { "code", index.data(Qt::UserRole).toString() }, { "name", index.data(Qt::DisplayRole).toString() } });
    }
    return list;
}

QString Settings::appliedLanguage() const
{
    return APPLICATION->translations() ? APPLICATION->translations()->selectedLanguage() : QStringLiteral("en_US");
}

QString Settings::updateChannel() const
{
    return value("UpdaterBetaChannel").toBool() ? QStringLiteral("beta") : QStringLiteral("stable");
}

void Settings::setUpdateChannel(const QString& channel)
{
    const bool beta = channel == QLatin1String("beta");
    put("UpdaterBetaChannel", beta);
    if (ExternalUpdater* updater = APPLICATION->updater())
        updater->setBetaAllowed(beta);
}

bool Settings::checkUpdatesOnStart() const
{
    ExternalUpdater* updater = APPLICATION->updater();
    return updater ? updater->getAutomaticallyChecksForUpdates() : false;
}

void Settings::setCheckUpdatesOnStart(bool on)
{
    if (ExternalUpdater* updater = APPLICATION->updater()) {
        updater->setAutomaticallyChecksForUpdates(on);
        emit changed();
    }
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
    const QString saved = value("PortalTheme").toString();
    return saved == QLatin1String("light") || saved == QLatin1String("system") ? saved : QStringLiteral("dark");
}

void Settings::setTheme(const QString& theme)
{
    if (theme == QLatin1String("dark") || theme == QLatin1String("light") || theme == QLatin1String("system"))
        put("PortalTheme", theme);
}

QColor Settings::accent() const
{
    const QColor saved(value("PortalAccent").toString());
    return saved.isValid() ? saved : QColor(QStringLiteral("#b46cff"));
}

void Settings::setAccent(const QColor& color)
{
    if (color.isValid())
        put("PortalAccent", color.name());
}

int Settings::uiScale() const
{
    return std::clamp(value("PortalUiScale").toInt(), 90, 125);
}

void Settings::setUiScale(int percent)
{
    put("PortalUiScale", std::clamp(percent, 90, 125));
}

bool Settings::reduceMotion() const
{
    return value("PortalReduceMotion").toBool();
}

void Settings::setReduceMotion(bool on)
{
    put("PortalReduceMotion", on);
}

QString Settings::libraryView() const
{
    return value("PortalLibraryView").toString() == QLatin1String("list") ? QStringLiteral("list") : QStringLiteral("grid");
}

void Settings::setLibraryView(const QString& view)
{
    if (view == QLatin1String("grid") || view == QLatin1String("list"))
        put("PortalLibraryView", view);
}

void Settings::setLibraryCovers(bool on)
{
    m_libraryCovers = on;
    emit changed();
}

void Settings::setCardSize(const QString& size)
{
    m_cardSize = size;
    emit changed();
}

bool Settings::sidebarCollapsed() const
{
    return value("PortalSidebarCollapsed").toBool();
}

void Settings::setSidebarCollapsed(bool on)
{
    put("PortalSidebarCollapsed", on);
}

bool Settings::dark() const
{
    return m_dark;
}

void Settings::applyLook()
{
    const bool dark = theme() == QLatin1String("system") ? QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light : theme() == QLatin1String("dark");
    if (dark == m_dark)
        return;
    m_dark = dark;
    applyWidgetTheme(dark);
    emit changed();
}

// The classic dialogs still use widgets. They get the launcher theme that matches the
// new window, unless the one chosen already does.
void Settings::applyWidgetTheme(bool dark)
{
    ThemeManager* themes = APPLICATION->themeManager();
    if (!themes)
        return;
    const QString current = value("ApplicationTheme").toString();
    const QStringList family = dark ? QStringList{ QStringLiteral("portal"), QStringLiteral("dark") } : QStringList{ QStringLiteral("bright") };
    if (family.contains(current))
        return;
    const QString id = dark ? QStringLiteral("portal") : QStringLiteral("bright");
    if (!themes->isValidApplicationTheme(id))
        return;
    put("ApplicationTheme", id);
    themes->setApplicationTheme(id);
}

// ---- Minecraft

int Settings::memoryMb() const
{
    return value("MaxMemAlloc").toInt();
}

void Settings::setMemoryMb(int mb)
{
    mb = std::clamp(mb, 512, 1 << 20);
    put("MaxMemAlloc", mb);
    // The launcher refuses a start whose minimum is above its maximum.
    if (value("MinMemAlloc").toInt() > mb)
        put("MinMemAlloc", mb);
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
    return value("AutomaticJavaDownload").toBool();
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
    return path.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(path));
}

void Settings::setJavaOverride(const QString& path)
{
    put("JavaPath", path.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(path)));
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
    const QString javaDir = APPLICATION->javaPath();
    const QString binary =
#ifdef Q_OS_WIN
        QStringLiteral("bin/javaw.exe");
#else
        QStringLiteral("bin/java");
#endif
    auto add = [&](const QString& path, const QString& version, const QString& vendor, bool managed) {
        const QString id = QDir::cleanPath(QDir::fromNativeSeparators(path));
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
    const QDir root(javaDir);
    for (const QFileInfo& entry : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString exe = QDir(entry.absoluteFilePath()).filePath(binary);
        if (!QFileInfo::exists(exe))
            continue;
        QString version;
        QString vendor;
        QFile release(QDir(entry.absoluteFilePath()).filePath(QStringLiteral("release")));
        if (release.open(QIODevice::ReadOnly)) {
            for (const QByteArray& line : release.readAll().split('\n')) {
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
    // Ones the launcher found on the PC, once it has looked.
    if (JavaInstallList* found = APPLICATION->javalist(); found->isLoaded()) {
        for (int i = 0; i < found->count(); i++) {
            if (const auto install = std::dynamic_pointer_cast<JavaInstall>(found->at(i)))
                add(install->path, install->id.toString(), QString(), false);
        }
    }
    // What is set now, if it is none of those.
    const QString chosen = javaOverride();
    if (!chosen.isEmpty() && !seen.contains(chosen.toLower()))
        add(chosen, QString(), QString(), false);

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

void Settings::setDiscordDetail(const QString& detail)
{
    m_discordDetail = detail;
    emit changed();
}

bool Settings::showOnline() const
{
    return value("ModrinthPresenceEnabled").toBool();
}

void Settings::setShowOnline(bool on)
{
    put("ModrinthPresenceEnabled", on);
}

void Settings::setShowPlaying(bool on)
{
    m_showPlaying = on;
    emit changed();
}

void Settings::setShowLibrary(bool on)
{
    m_showLibrary = on;
    emit changed();
}

bool Settings::optimizeResourcePacks() const
{
    return value("OptimizeSharedPacks").toBool();
}

void Settings::setOptimizeResourcePacks(bool on)
{
    put("OptimizeSharedPacks", on);
}

// ---- Defaults

QStringList Settings::changedKeys() const
{
    QStringList keys;
    for (const QString& key : kStored) {
        const QVariant now = property(key.toUtf8().constData());
        const QVariant def = m_defaults.value(key);
        const bool same = key == QLatin1String("accent") ? now.value<QColor>().name() == def.toString() : now == def;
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
        def = QVariant::fromValue(QColor(def.toString()));
    setProperty(key.toUtf8().constData(), def);
}

QVariantMap Settings::has() const
{
    return QVariantMap{ { "updates", APPLICATION->updaterEnabled() },
                        { "updateAuto", APPLICATION->updater() != nullptr },
                        { "uiScale", true },
                        { "doubleClick", true },
                        { "fullscreen", false },
                        { "libraryCovers", false },
                        { "cardSize", false },
                        { "discordDetail", false },
                        { "showPlaying", false },
                        { "showLibrary", false },
                        { "releaseNotes", !m_releaseNotes.isEmpty() },
                        // Provided by the settings sync backend, when that is part of the build.
                        { "sync", qmlTypeId("Portal.Backend", 1, 0, "SettingsSync") >= 0 } };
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
    for (const InstanceItem* item : m_library->instances()) {
        BaseInstance* instance = item->instance();
        if (!instance)
            continue;
        SettingsObject* s = instance->settings();
        auto entry = [item](const QString& text) {
            return QVariantMap{ { "instanceId", item->instanceId() }, { "name", item->name() }, { "value", text } };
        };
        if (s->get("OverrideMemory").toBool())
            memory.append(entry(memoryText(s->get("MaxMemAlloc").toInt())));
        if (s->get("OverrideWindow").toBool())
            window.append(entry(s->get("LaunchMaximized").toBool() ? tr("Maximized")
                                                                    : tr("%1 x %2").arg(s->get("MinecraftWinWidth").toInt()).arg(s->get("MinecraftWinHeight").toInt())));
        if (s->get("OverrideJavaLocation").toBool())
            java.append(entry(tr("Java chosen by hand")));
    }
    m_overrides.clear();
    if (!memory.isEmpty())
        m_overrides.insert("memoryMb", memory);
    if (!window.isEmpty())
        m_overrides.insert("windowMode", window);
    if (!java.isEmpty())
        m_overrides.insert("javaAutomatic", java);
    m_overridesFresh = true;
    return m_overrides;
}

QVariantList Settings::overridesFor(const QString& key) const
{
    return overrides().value(key).toList();
}

namespace {

const char* overrideFlag(const QString& key)
{
    if (key == QLatin1String("memoryMb"))
        return "OverrideMemory";
    if (key == QLatin1String("windowMode"))
        return "OverrideWindow";
    if (key == QLatin1String("javaAutomatic"))
        return "OverrideJavaLocation";
    return nullptr;
}

}  // namespace

void Settings::clearOverrides(const QString& key)
{
    const char* flag = overrideFlag(key);
    if (!flag)
        return;
    for (const QVariant& entry : overridesFor(key)) {
        if (auto* instance = m_library->itemFor(entry.toMap().value("instanceId").toString()); instance && instance->instance())
            instance->instance()->settings()->set(QString::fromLatin1(flag), false);
    }
    m_overridesFresh = false;
    emit overridesChanged();
}

// Gives instances their own value back: the values were never removed, only switched off.
void Settings::setOverrides(const QVariantMap& map)
{
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        const char* flag = overrideFlag(it.key());
        if (!flag)
            continue;
        for (const QVariant& entry : it.value().toList()) {
            if (auto* instance = m_library->itemFor(entry.toMap().value("instanceId").toString()); instance && instance->instance())
                instance->instance()->settings()->set(QString::fromLatin1(flag), true);
        }
    }
    m_overridesFresh = false;
    emit overridesChanged();
}

// ---- Instance folders

QStringList Settings::additionalFolders() const
{
    QStringList list = value("AdditionalInstanceDirs").toStringList();
    list.removeAll(QString());
    return list;
}

QVariantMap Settings::folderInfo(const QString& path, bool primary) const
{
    int count = 0;
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance() && samePath(QFileInfo(item->instance()->instanceRoot()).absolutePath(), path))
            count++;
    }
    const PortalSettings::DriveInfo drive = PortalSettings::driveOf(path);
    return QVariantMap{ { "path", QDir::toNativeSeparators(path) },
                        { "drive", drive.drive },
                        { "primary", primary },
                        { "instanceCount", count },
                        { "bytes", m_folderBytes ? m_folderBytes(path) : 0.0 },
                        { "freeBytes", static_cast<double>(drive.freeBytes) },
                        { "totalBytes", static_cast<double>(drive.totalBytes) } };
}

QVariantList Settings::instanceFolders() const
{
    QVariantList list;
    const QStringList dirs = APPLICATION->instances()->instanceDirs();
    for (int i = 0; i < dirs.size(); i++)
        list.append(folderInfo(dirs.at(i), i == 0));
    return list;
}

bool Settings::addInstanceFolderPath(const QString& path)
{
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
    // Java cannot start a game from a path with a "!" in it, so the launcher warns the same way.
    if (FS::checkProblemticPathJava(QDir(cooked))) {
        m_app->toast(QStringLiteral("warning"), tr("Java cannot start games from this folder"),
                     tr("Its path has a \"!\" in it. Pick a folder without one."));
        return false;
    }
    QStringList extra = additionalFolders();
    extra.append(cooked);
    put("AdditionalInstanceDirs", extra);
    emit instanceFolderAdded(QDir::toNativeSeparators(cooked));
    return true;
}

void Settings::addInstanceFolder()
{
    if (scripted())
        return;
    const QString start = APPLICATION->instances()->primaryDir();
    const QString dir = QFileDialog::getExistingDirectory(nullptr, tr("Instance folder"), start);
    if (!dir.isEmpty())
        addInstanceFolderPath(dir);
}

void Settings::removeInstanceFolder(const QString& path)
{
    const QStringList dirs = APPLICATION->instances()->instanceDirs();
    // The first one is where new instances go; it stays until another takes over.
    if (dirs.isEmpty() || samePath(dirs.first(), path))
        return;
    QStringList extra = additionalFolders();
    extra.removeIf([&path](const QString& dir) { return samePath(dir, path); });
    put("AdditionalInstanceDirs", extra);
}

void Settings::restoreInstanceFolder(const QVariantMap& folder, int index)
{
    const QString path = folder.value("path").toString();
    if (path.isEmpty())
        return;
    QStringList extra = additionalFolders();
    const bool there = std::any_of(extra.begin(), extra.end(), [&path](const QString& dir) { return samePath(dir, path); });
    if (!there) {
        // The list on screen counts the default folder first.
        extra.insert(std::clamp(index - 1, 0, static_cast<int>(extra.size())), QDir::cleanPath(QDir::fromNativeSeparators(path)));
        put("AdditionalInstanceDirs", extra);
    }
}

void Settings::setPrimaryFolder(const QString& path)
{
    const QStringList dirs = APPLICATION->instances()->instanceDirs();
    if (dirs.isEmpty() || samePath(dirs.first(), path))
        return;
    const QString cooked = QDir::cleanPath(QDir::fromNativeSeparators(path));
    // The old default stays in the list; the extra folders are written first so that no
    // moment of this has the library looking at a half-made list.
    QStringList extra = additionalFolders();
    extra.removeIf([&cooked](const QString& dir) { return samePath(dir, cooked); });
    extra.append(dirs.first());
    put("AdditionalInstanceDirs", extra);
    put("InstanceDir", cooked);
}

// ---- Updates

void Settings::checkForUpdates()
{
    if (m_updateState == QLatin1String("checking"))
        return;
    auto finish = [this](const QString& state, const QString& error) {
        m_updateState = state;
        m_updateError = error;
        m_lastUpdateCheck = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
        emit updateChanged();
    };
    if (!APPLICATION->updaterEnabled()) {
        finish(QStringLiteral("failed"), tr("This copy of Portal does not update itself."));
        return;
    }
    if (!m_probe) {
        m_probe = new PortalSettings::UpdateProbe(this);
        connect(m_probe, &PortalSettings::UpdateProbe::finished, this, [this](const PortalSettings::UpdateAnswer& answer) {
            m_lastUpdateCheck = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
            using Kind = PortalSettings::UpdateAnswer::Kind;
            m_updateVersion = answer.versionName;
            m_updateTag = answer.versionTag;
            // The first paragraph of the release notes is what the row shows.
            m_updateSummary = answer.notes.section(QStringLiteral("\n\n"), 0, 0).simplified();
            m_updateError = answer.error;
            m_updateState = answer.kind == Kind::Available ? QStringLiteral("available")
                            : answer.kind == Kind::Current ? QStringLiteral("current")
                                                           : QStringLiteral("failed");
            emit updateChanged();
        });
    }
    m_updateState = QStringLiteral("checking");
    m_updateError.clear();
    emit updateChanged();
    const QString program = FS::PathCombine(APPLICATION->root(), Application::updaterBinaryName());
    m_probe->start(program, APPLICATION->dataRoot(), value("UpdaterBetaChannel").toBool());
}

// Hands over to the program that does the installing, as the classic window does: it is
// started on its own and this one leaves so that it can replace the files.
void Settings::installUpdate()
{
    if (m_updateState != QLatin1String("available") || m_updateTag.isEmpty())
        return;
    if (scripted()) {
        qInfo() << "Scripted run, not installing" << m_updateTag;
        return;
    }
    if (!m_library->running().isEmpty()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("Portal cannot update while a game is running."));
        return;
    }
    QStringList args = { QStringLiteral("--dir"), APPLICATION->dataRoot(), QStringLiteral("--install-version"), m_updateTag };
    if (value("UpdaterBetaChannel").toBool())
        args.append(QStringLiteral("--pre-release"));
    QProcess process;
    process.setProgram(FS::PathCombine(APPLICATION->root(), Application::updaterBinaryName()));
    process.setArguments(args);
#ifdef Q_OS_WIN
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("__COMPAT_LAYER"), QStringLiteral("RUNASINVOKER"));
    process.setProcessEnvironment(env);
#endif
    if (!process.startDetached()) {
        m_updateState = QStringLiteral("failed");
        m_updateError = tr("The updater could not be started: %1").arg(process.errorString());
        emit updateChanged();
        return;
    }
    QCoreApplication::exit();
}

// Starts the launcher again a moment after this one has left, so the check for a second
// copy does not hand the start back to a process that is closing.
void Settings::restart()
{
    if (scripted()) {
        qInfo() << "Scripted run, not restarting";
        return;
    }
    if (!m_library->running().isEmpty()) {
        m_app->toast(QStringLiteral("info"), tr("Close the game first"), tr("Portal cannot restart while a game is running."));
        return;
    }
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QStringList quoted;
    for (const QString& arg : QCoreApplication::arguments().mid(1))
        quoted.append(QLatin1Char('"') + arg + QLatin1Char('"'));
#ifdef Q_OS_WIN
    QProcess helper;
    helper.setProgram(QStringLiteral("cmd.exe"));
    helper.setNativeArguments(QStringLiteral("/c ping -n 3 127.0.0.1 >nul & start \"\" \"%1\" %2").arg(exe, quoted.join(QLatin1Char(' '))));
    helper.startDetached();
#else
    QProcess::startDetached(QStringLiteral("sh"), { QStringLiteral("-c"), QStringLiteral("sleep 2; exec \"$0\" \"$@\""), exe });
#endif
    QCoreApplication::quit();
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
        const QString html = QString::fromUtf8(file.readAll()).arg(BuildConfig.LAUNCHER_DISPLAYNAME, tr("Prism Launcher Developers"), tr("MultiMC Developers"),
                                                                    tr("With special thanks to"));
        for (const PortalSettings::CreditSection& section : PortalSettings::parseCredits(html))
            add(section.title, section.names.join(QStringLiteral(", ")), QString());
    }
    return list;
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
    add(QStringLiteral("source"), BuildConfig.LAUNCHER_GIT);
    add(QStringLiteral("issues"), BuildConfig.BUG_TRACKER_URL);
    return list;
}

}  // namespace Portal
