// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsMore.h"
#include "SystemWords.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "InstanceSettings.h"
#include "portalsettings/SettingsChecks.h"
#include "translations/TranslationsModel.h"
#include "java/JavaChecker.h"
#include "java/JavaInstallList.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "portalsettings/SettingsCatalog.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

using PortalSettings::CatalogEntry;
using PortalSettings::launcherCatalog;

// A scripted run must not open dialogs or start programs.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

const CatalogEntry* entryFor(const QString& key)
{
    return PortalSettings::findEntry(launcherCatalog(), key);
}

bool onThisPlatform(const CatalogEntry& entry)
{
#ifdef Q_OS_LINUX
    Q_UNUSED(entry);
    return true;
#else
    return entry.platform == PortalSettings::Platform::Any;
#endif
}

// Rows of the settings page that are advanced and are built by hand, so they are not in the table.
const QStringList kHandBuiltAdvanced = { QStringLiteral("environment"), QStringLiteral("offlineAccount"), QStringLiteral("javaTest") };

// What the keys that wait for a restart held when this run began. Taken once per process:
// the window can be made again, the run it belongs to cannot.
QVariantMap& startValues()
{
    static QVariantMap values;
    return values;
}

// What a check of a path found, as the row says it.
QString folderWords(PortalSettings::PathState state, const QString& path)
{
    using PortalSettings::PathState;
    switch (state) {
        case PathState::DriveGone: {
            const QString drive = QDir::toNativeSeparators(PortalSettings::pathDrive(path));
            return drive.startsWith(QLatin1String("\\\\")) ? SettingsMore::tr("%1 does not answer. Is the network drive connected?").arg(drive)
                                                            : SettingsMore::tr("Drive %1 is not connected. Plug it in, or pick another folder.").arg(drive.left(2));
        }
        case PathState::Missing:
            return SettingsMore::tr("There is no folder here any more. Pick one that exists.");
        case PathState::NotAFolder:
            return SettingsMore::tr("That is a file, not a folder.");
        default:
            return {};
    }
}

QString programWords(PortalSettings::PathState state, const QString& path)
{
    using PortalSettings::PathState;
    switch (state) {
        case PathState::DriveGone:
            return SettingsMore::tr("Drive %1 is not connected, so this program cannot start.").arg(QDir::toNativeSeparators(PortalSettings::pathDrive(path)).left(2));
        case PathState::Missing:
            return QDir::isRelativePath(path) ? (OnWindows ? SettingsMore::tr("Windows cannot find a program called %1.") : SettingsMore::tr("Your system cannot find a program called %1.")).arg(path.trimmed())
                                              : SettingsMore::tr("There is no program at that path any more.");
        case PathState::NotAProgram:
            return (OnWindows ? SettingsMore::tr("That file is not a program Windows can start.") : SettingsMore::tr("That file is not a program that can be started here. It may not be marked as one."));
        default:
            return {};
    }
}

QString fileWords(PortalSettings::PathState state, const QString& path)
{
    using PortalSettings::PathState;
    switch (state) {
        case PathState::DriveGone:
            return SettingsMore::tr("Drive %1 is not connected.").arg(QDir::toNativeSeparators(PortalSettings::pathDrive(path)).left(2));
        case PathState::Missing:
            return SettingsMore::tr("There is no file at that path. The game will not start with it.");
        case PathState::NotAFile:
            return SettingsMore::tr("That is a folder. Point to the library file itself.");
        default:
            return {};
    }
}

// The settings a test of Java starts it with.
const QStringList& javaTestIds()
{
    static const QStringList ids = { QStringLiteral("JavaPath"), QStringLiteral("JvmArgs"), QStringLiteral("MinMemAlloc"), QStringLiteral("MaxMemAlloc") };
    return ids;
}

QStringList javaTestValues()
{
    QStringList out;
    for (const QString& id : javaTestIds())
        out.append(APPLICATION->settings()->get(id).toString());
    return out;
}

}  // namespace

const QStringList& SettingsMore::restartOnly()
{
    static const QStringList keys = { QStringLiteral("javaDir"), QStringLiteral("skinsDir"), QStringLiteral("systemTitleBar"),
                                      QStringLiteral("systemLocale"), QStringLiteral("uiStyle") };
    return keys;
}

SettingsMore::SettingsMore(QObject* parent) : QQmlPropertyMap(this, parent)
{
    SettingsObject* settings = APPLICATION->settings();
    for (const CatalogEntry& entry : launcherCatalog()) {
        const QString key = QString::fromLatin1(entry.key);
        const QString id = QString::fromLatin1(entry.id);
        Setting* setting = settings->getSetting(id).get();
        if (!setting || !onThisPlatform(entry))
            continue;
        m_defaults.insert(key, PortalSettings::toPage(entry, setting->defValue()));
        load(key);
        // The classic window writes the same ids; what it changes shows up here.
        connect(setting, &Setting::SettingChanged, this, [this, key] {
            load(key);
            emit changed();
        });
        connect(setting, &Setting::settingReset, this, [this, key] {
            load(key);
            emit changed();
        });
    }
    if (Setting* env = settings->getSetting(QStringLiteral("Env")).get()) {
        connect(env, &Setting::SettingChanged, this, &SettingsMore::changed);
        connect(env, &Setting::settingReset, this, &SettingsMore::changed);
    }

    if (startValues().isEmpty()) {
        for (const QString& key : restartOnly())
            startValues().insert(key, value(key));
    }

    // The paths are looked at a moment after the last change of a burst, off the window's thread:
    // a drive that was unplugged can keep a question about it waiting for seconds.
    m_checkTimer = new QTimer(this);
    m_checkTimer->setSingleShot(true);
    m_checkTimer->setInterval(150);
    connect(m_checkTimer, &QTimer::timeout, this, &SettingsMore::checkPaths);
    connect(this, &SettingsMore::changed, m_checkTimer, qOverload<>(&QTimer::start));
    for (const char* id : { "JavaPath", "AutomaticJavaSwitch" }) {
        if (Setting* java = settings->getSetting(QString::fromLatin1(id)).get()) {
            connect(java, &Setting::SettingChanged, m_checkTimer, qOverload<>(&QTimer::start));
            connect(java, &Setting::settingReset, m_checkTimer, qOverload<>(&QTimer::start));
        }
    }
    m_checkTimer->start();
    for (const QString& id : javaTestIds()) {
        if (Setting* tested = settings->getSetting(id).get()) {
            connect(tested, &Setting::SettingChanged, this, &SettingsMore::dropOldJavaTest);
            connect(tested, &Setting::settingReset, this, &SettingsMore::dropOldJavaTest);
        }
    }
}

QStringList SettingsMore::restartKeys() const
{
    QStringList out;
    for (const QString& key : restartOnly()) {
        if (startValues().contains(key) && value(key) != startValues().value(key))
            out.append(key);
    }
    return out;
}

void SettingsMore::checkPaths()
{
    if (m_checking) {
        m_checkAgain = true;
        return;
    }
    m_checking = true;

    struct Ask {
        QString key;
        QString path;
        enum { Folder, Program, File } kind;
    };
    QList<Ask> asks;
    for (const char* key : { "modsDir", "iconsDir", "javaDir", "skinsDir", "downloadsDir" })
        asks.append({ QString::fromLatin1(key), value(QString::fromLatin1(key)).toString(), Ask::Folder });
    asks.append({ QStringLiteral("jsonEditor"), value(QStringLiteral("jsonEditor")).toString(), Ask::Program });
    // A library path only counts while its switch is on.
    const QList<QPair<const char*, const char*>> libraries = { { "nativeGlfw", "glfwPath" }, { "nativeOpenAl", "openAlPath" }, { "nativeSdl", "sdlPath" } };
    for (const auto& [toggle, key] : libraries) {
        if (value(QString::fromLatin1(toggle)).toBool())
            asks.append({ QString::fromLatin1(key), value(QString::fromLatin1(key)).toString(), Ask::File });
    }
    SettingsObject* settings = APPLICATION->settings();
    if (!settings->get(QStringLiteral("AutomaticJavaSwitch")).toBool())
        asks.append({ QStringLiteral("javaOverride"), settings->get(QStringLiteral("JavaPath")).toString(), Ask::File });

    QVariantMap found;
    // Said at once: nothing on disk to ask.
    const QString proxy = value(QStringLiteral("proxyType")).toString();
    if ((proxy == QLatin1String("socks5") || proxy == QLatin1String("http")) && value(QStringLiteral("proxyAddress")).toString().trimmed().isEmpty())
        found.insert(QStringLiteral("proxyAddress"), tr("A proxy needs an address. Until it has one, downloads go out directly."));

    QPointer<SettingsMore> self(this);
    (void)QtConcurrent::run([self, asks, found] {
        QVariantMap out = found;
        for (const Ask& ask : asks) {
            QString words;
            if (ask.kind == Ask::Folder) {
                words = folderWords(PortalSettings::folderState(ask.path), ask.path);
            } else if (ask.kind == Ask::Program) {
                words = programWords(PortalSettings::programState(ask.path), ask.path);
            } else {
                const PortalSettings::PathState state = PortalSettings::fileState(ask.path);
                if (ask.key == QLatin1String("javaOverride") && state != PortalSettings::PathState::Fine)
                    words = state == PortalSettings::PathState::DriveGone ? fileWords(state, ask.path)
                                                                          : SettingsMore::tr("That Java is no longer on this PC. Pick another, or let Portal manage Java.");
                else
                    words = fileWords(state, ask.path);
            }
            if (!words.isEmpty())
                out.insert(ask.key, words);
        }
        if (QCoreApplication* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(
                app,
                [self, out] {
                    if (self)
                        self->pathsChecked(out);
                },
                Qt::QueuedConnection);
        }
    });
}

void SettingsMore::pathsChecked(const QVariantMap& problems)
{
    m_checking = false;
    if (std::exchange(m_checkAgain, false)) {
        checkPaths();
        return;
    }
    if (problems == m_problems)
        return;
    m_problems = problems;
    emit problemsChanged();
}

void SettingsMore::load(const QString& key)
{
    if (const CatalogEntry* entry = entryFor(key))
        insert(key, PortalSettings::toPage(*entry, APPLICATION->settings()->get(QString::fromLatin1(entry->id))));
}

QVariantMap SettingsMore::levels() const
{
    return PortalSettings::levels(launcherCatalog(), kHandBuiltAdvanced);
}

QStringList SettingsMore::changedKeys() const
{
    QStringList out;
    for (auto it = m_defaults.constBegin(); it != m_defaults.constEnd(); ++it) {
        if (value(it.key()) != it.value())
            out.append(it.key());
    }
    if (!environment().isEmpty())
        out.append(QStringLiteral("environment"));
    return out;
}

void SettingsMore::store(const QString& key, const QVariant& stored)
{
    const CatalogEntry* entry = entryFor(key);
    if (!entry)
        return;
    SettingsObject* settings = APPLICATION->settings();
    const QString id = QString::fromLatin1(entry->id);
    QVariant value = stored;

    if (key == QLatin1String("systemLocale")) {
        // The same way the classic language page sets it, which also tells Qt the new locale.
        if (TranslationsModel* translations = APPLICATION->translations()) {
            translations->setUseSystemLocale(value.toBool());
            return;
        }
    } else if (key == QLatin1String("minMemoryMb")) {
        // The launcher refuses a start whose minimum is above its maximum.
        value = std::min(value.toInt(), settings->get(QStringLiteral("MaxMemAlloc")).toInt());
    } else if (key == QLatin1String("jsonEditor")) {
        // A bare program name ("code") is looked up the way a terminal would.
        const QString program = value.toString();
        if (!program.isEmpty() && !QFileInfo::exists(program)) {
            const QString found = QStandardPaths::findExecutable(program);
            if (!found.isEmpty())
                value = found;
        }
    } else if (key == QLatin1String("modrinthToken")) {
        const QString token = value.toString();
        if (token == settings->get(id).toString())
            return;
        // The token is the signed-in identity for friends and shared packs, so the
        // id of whoever was signed in before must not stay behind.
        if (token.isEmpty()) {
            ModrinthShared::clearSession();
            return;
        }
        settings->set(id, token);
        settings->set(QStringLiteral("ModrinthShareUserId"), QString());
        settings->set(QStringLiteral("ModrinthShareUsername"), QString());
        settings->set(QStringLiteral("ModrinthShareTokenIsSession"), QString());
        settings->set(QStringLiteral("ModrinthShareRefreshAfter"), QString());
        if (!scripted()) {
            ModrinthShared::validateToken(APPLICATION, token, [token](const ModrinthShared::Response& answer) {
                // An answer that comes after the token was cleared or replaced is about a token no longer in use.
                if (answer.ok && answer.json.isObject() && ModrinthShared::token() == token) {
                    const QJsonObject user = answer.json.object();
                    ModrinthShared::storeSession(token, user.value("id").toString(), user.value("username").toString(), false);
                }
            });
        }
        return;
    }
    settings->set(id, value);
    applied(key);
}

// Settings that something has to be told about, beyond being saved.
void SettingsMore::applied(const QString& key)
{
    if (!key.startsWith(QLatin1String("proxy")))
        return;
    SettingsObject* s = APPLICATION->settings();
    APPLICATION->updateProxySettings(s->get("ProxyType").toString(), s->get("ProxyAddr").toString(), s->get("ProxyPort").toInt(),
                                     s->get("ProxyUser").toString(), s->get("ProxyPass").toString());
}

QVariant SettingsMore::updateValue(const QString& key, const QVariant& input)
{
    const CatalogEntry* entry = entryFor(key);
    if (!entry)
        return value(key);
    const QVariant stored = PortalSettings::toStored(*entry, input);
    // Something the setting cannot take: the page keeps showing what is saved.
    if (!stored.isValid())
        return value(key);
    store(key, stored);
    return PortalSettings::toPage(*entry, APPLICATION->settings()->get(QString::fromLatin1(entry->id)));
}

void SettingsMore::reset(const QString& key)
{
    if (key == QLatin1String("environment")) {
        APPLICATION->settings()->reset(QStringLiteral("Env"));
        emit changed();
        return;
    }
    const CatalogEntry* entry = entryFor(key);
    if (!entry || !m_defaults.contains(key))
        return;
    store(key, PortalSettings::toStored(*entry, m_defaults.value(key)));
    load(key);
    emit changed();
}

// ---- Variables for the game

QVariantList SettingsMore::environment() const
{
    return InstanceSettings::environmentList(APPLICATION->settings()->get(QStringLiteral("Env")).toString());
}

QString SettingsMore::setEnvironment(const QString& name, const QString& value)
{
    const QString clean = name.trimmed();
    QString problem = InstanceSettings::environmentNameProblem(clean);
    if (problem.isEmpty())
        problem = InstanceSettings::environmentValueProblem(value);
    if (!problem.isEmpty())
        return problem;
    SettingsObject* settings = APPLICATION->settings();
    // Never null: an empty value still sets the variable.
    settings->set(QStringLiteral("Env"),
                  InstanceSettings::environmentWith(settings->get(QStringLiteral("Env")).toString(), clean, value.isNull() ? QStringLiteral("") : value));
    return {};
}

void SettingsMore::removeEnvironment(const QString& name)
{
    SettingsObject* settings = APPLICATION->settings();
    settings->set(QStringLiteral("Env"), InstanceSettings::environmentWith(settings->get(QStringLiteral("Env")).toString(), name, QString()));
}

// ---- Pickers

void SettingsMore::browseFolder(const QString& key)
{
    if (scripted() || !entryFor(key))
        return;
    // Folders are kept relative to the data folder when they are inside it.
    const QDir root(APPLICATION->dataRoot());
    const QString now = root.absoluteFilePath(value(key).toString());
    const QString picked = QFileDialog::getExistingDirectory(nullptr, tr("Choose a folder"), now);
    if (picked.isEmpty())
        return;
    const QString relative = root.relativeFilePath(picked);
    insert(key, updateValue(key, relative.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(relative) ? QDir::toNativeSeparators(picked) : relative));
    emit changed();
}

void SettingsMore::browseProgram(const QString& key)
{
    if (scripted() || !entryFor(key))
        return;
    const QString now = value(key).toString();
    const QString picked = QFileDialog::getOpenFileName(nullptr, tr("Choose a program"), now.isEmpty() ? QString() : QFileInfo(now).absolutePath(),
#ifdef Q_OS_WIN
                                                        tr("Programs (*.exe *.bat *.cmd);;All files (*)")
#else
                                                        tr("All files (*)")
#endif
    );
    if (picked.isEmpty())
        return;
    insert(key, updateValue(key, QDir::toNativeSeparators(picked)));
    emit changed();
}

// ---- Java

void SettingsMore::setJavaTest(const QString& state, const QString& text)
{
    m_javaTestState = state;
    m_javaTestText = text;
    emit javaTestChanged();
}

// The answer is about the program, the arguments and the memory it was asked with. A test still running
// goes on to its end, and is not heard when they are others by then.
void SettingsMore::dropOldJavaTest()
{
    if (m_javaTestState == QLatin1String("idle") || m_javaTestedWith == javaTestValues())
        return;
    m_javaTestNext.clear();
    setJavaTest(QStringLiteral("idle"), QString());
}

void SettingsMore::testJava(const QString& path)
{
    if (m_javaTest) {
        if (m_javaTestState == QLatin1String("idle")) {
            m_javaTestNext = path;
            setJavaTest(QStringLiteral("running"), tr("Starting Java to see whether it runs."));
        }
        return;
    }
    if (scripted()) {
        qInfo() << "Scripted run, not starting Java at" << path;
        return;
    }
    m_javaTestedWith = javaTestValues();
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        setJavaTest(QStringLiteral("bad"), tr("There is no Java program at that path."));
        return;
    }
    SettingsObject* s = APPLICATION->settings();
    auto* checker = new JavaChecker(path, s->get("JvmArgs").toString(), s->get("MinMemAlloc").toInt(), s->get("MaxMemAlloc").toInt(), 0);
    m_javaTest.reset(checker);
    connect(checker, &JavaChecker::checkFinished, this, [this](const JavaChecker::Result& result) {
        using Validity = JavaChecker::Result::Validity;
        if (m_javaTestedWith != javaTestValues()) {
            m_javaTest.reset();
            if (const QString next = std::exchange(m_javaTestNext, QString()); !next.isEmpty())
                testJava(next);
            return;
        }
        m_javaTestNext.clear();
        if (result.validity == Validity::Valid) {
            setJavaTest(QStringLiteral("good"),
                        tr("Java %1 (%2) starts with this memory and these arguments.").arg(result.javaVersion.toString(), result.realPlatform));
        } else if (result.validity == Validity::ReturnedInvalidData) {
            setJavaTest(QStringLiteral("bad"), tr("That program started, but it doesn't seem to be Java."));
        } else {
            // What Java itself printed names the argument it choked on.
            const QStringList lines = result.errorLog.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            const QString said = lines.isEmpty() ? QString() : lines.first().trimmed().left(160);
            setJavaTest(QStringLiteral("bad"), said.isEmpty() ? tr("Java did not start with this memory and these arguments.")
                                                              : tr("Java did not start: %1").arg(said));
        }
        m_javaTest.reset();
    });
    setJavaTest(QStringLiteral("running"), tr("Starting Java to see whether it runs."));
    checker->start();
}

void SettingsMore::findJava()
{
    if (m_javaSearch || scripted())
        return;
    JavaInstallList* list = APPLICATION->javalist();
    if (!list)
        return;
    m_javaSearch = list->getLoadTask();
    connect(m_javaSearch.get(), &Task::finished, this, [this] {
        m_javaSearch.reset();
        emit javaSearchChanged();
        emit javaFound();
    });
    emit javaSearchChanged();
    m_javaSearch->start();
}

// The fonts do not change while the launcher runs, so they are looked for once, and not before the row that offers them
// is there: it has Windows open every font on the PC.
void SettingsMore::listFixedFonts()
{
    static QStringList found;
    static bool known = false;
    static QList<QPointer<SettingsMore>> waiting;
    if (known) {
        m_fixedFonts = found;
        return;
    }
    waiting.append(this);
    if (waiting.size() > 1)
        return;
    // The font database locks itself for every call. Without a breath in between, the window waited for the last one
    // before it could write a word.
    (void)QtConcurrent::run([] {
        QStringList fonts;
        for (const QString& family : QFontDatabase::families()) {
            if (QFontDatabase::isFixedPitch(family) && !QFontDatabase::isPrivateFamily(family))
                fonts.append(family);
            QThread::msleep(1);
        }
        QMetaObject::invokeMethod(
            qApp,
            [fonts] {
                found = fonts;
                known = true;
                const QList<QPointer<SettingsMore>> told = std::exchange(waiting, {});
                for (const QPointer<SettingsMore>& each : told) {
                    if (each) {
                        each->m_fixedFonts = fonts;
                        emit each->fixedFontsChanged();
                    }
                }
            },
            Qt::QueuedConnection);
    });
}

QStringList SettingsMore::fixedFonts()
{
    if (!std::exchange(m_fontsAsked, true))
        listFixedFonts();
    QStringList fonts = m_fixedFonts;
    // The one in use is offered even when Windows no longer calls it fixed width.
    const QString now = value(QStringLiteral("consoleFont")).toString();
    if (!now.isEmpty() && !fonts.contains(now))
        fonts.prepend(now);
    return fonts;
}

// ---- Accounts

QString SettingsMore::offlineNameProblem(const QString& name)
{
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9_]+$"));
    if (name.length() < 3)
        return tr("A name needs at least 3 characters.");
    if (name.length() > 16)
        return tr("A name can be 16 characters at most.");
    if (!allowed.match(name).hasMatch())
        return tr("Only letters, digits and underscores work in a Minecraft name.");
    return {};
}

QString SettingsMore::addOfflineAccount(const QString& name)
{
    const QString clean = name.trimmed();
    const QString problem = offlineNameProblem(clean);
    if (!problem.isEmpty())
        return problem;
    AccountList* accounts = APPLICATION->accounts();
    if (!accounts)
        return tr("The accounts could not be read.");
    // The same rule as everywhere in the launcher: the game has to be owned first.
    if (!accounts->anyAccountIsValid())
        return tr("Add a Microsoft account that owns Minecraft first.");
    const MinecraftAccountPtr account = MinecraftAccount::createOffline(clean);
    if (!account)
        return tr("That account could not be made.");
    // An offline account has nothing to ask anyone; this finishes on the spot.
    account->login()->start();
    accounts->addAccount(account);
    if (accounts->count() == 1)
        accounts->setDefaultAccount(account);
    return {};
}

}  // namespace Portal
