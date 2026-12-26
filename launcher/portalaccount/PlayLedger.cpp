// SPDX-License-Identifier: GPL-3.0-only
#include "PlayLedger.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QSysInfo>
#include <QThread>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>

#include "Application.h"
#include "AccountStore.h"
#include "BuildConfig.h"
#include "InstanceList.h"
#include "HardwareInfo.h"
#include "home/HomeRecorder.h"
#include "Later.h"
#include "Account.h"
#include "minecraft/mod/MetadataHandler.h"
#include "minecraft/runtime/GpuAdapters.h"

namespace PortalAccount {

namespace {

PlayLedger* s_current = nullptr;

QString pendingNote()
{
    return QStringLiteral("stats:instances");
}
// What the service last took for each instance, as a short hash of it: an instance that did not change is not sent again.
QString describedNote()
{
    return QStringLiteral("stats:described");
}
// Feature use as each day's total so far, by day. The service keeps the larger total it is given, so a total sent
// twice counts once.
QString usesNote()
{
    return QStringLiteral("stats:uses");
}
// A number of this PC's own that nobody is told. With a day it makes the mark that keeps two PCs' counts of that day
// apart, and another day's mark cannot be told to be of the same PC.
QString usesKeyNote()
{
    return QStringLiteral("stats:usesKey");
}
// The totals the service last took for each day: a day is sent again only when its total grew.
QString usesTakenNote()
{
    return QStringLiteral("stats:usesTaken");
}
// The day the PC was last sent to a service that does not say which one it has.
QString setupDayNote()
{
    return QStringLiteral("stats:setupDay");
}
// How far somebody got: {instance, play, up} with the first time of each, and `stopped`.
QString stepsNote()
{
    return QStringLiteral("help:steps");
}
// The starts of the game that wait to be sent.
QString startsNote()
{
    return QStringLiteral("help:starts");
}
// The name of the graphics card the last game ran on.
QString cardNote()
{
    return QStringLiteral("help:card");
}

constexpr qsizetype kStartsAtOnce = 100;
constexpr qsizetype kStartsWaitingAtMost = 300;
constexpr qint64 kOfferAgainAfter = 60LL * 60 * 1000;

QString systemName()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("linux");
#else
    return {};
#endif
}

// "2.3.0" out of whatever a build calls itself.
QString launcherVersion()
{
    static const QRegularExpression version(QStringLiteral("^\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}"));
    return version.match(BuildConfig.versionString()).captured(0);
}

bool hasInstances()
{
    const Application* launcher = APPLICATION_DYN;
    return launcher && launcher->instances() && launcher->instances()->count() > 0;
}

// No PC runs Portal earlier than this: a moment before it was read off a wrong clock. The service draws the same line.
constexpr qint64 kFirstMoment = 1'200'000'000'000;

// When a game first came up on this PC, by Portal's own history of play; 0 when none did. Not by the time an instance
// says it was played: that one counts from the start of the process, and comes along with an imported instance.
qint64 firstPlayed()
{
    const Application* launcher = APPLICATION_DYN;
    return launcher && launcher->instances() ? PlayLedger::firstUp(Portal::Home::SessionRecorder::ensure()->log().sessions(), QDateTime::currentMSecsSinceEpoch()) : 0;
}

// What the service takes in one round, and what a PC keeps while it cannot send.
constexpr qsizetype kInstancesAtOnce = 50;
constexpr qsizetype kInstanceBytesAtOnce = 1536 * 1024;
constexpr qsizetype kInstancesWaitingAtMost = 200;
constexpr qsizetype kModsAnInstance = 600;
constexpr qsizetype kUseDaysAtOnce = 7;
constexpr qsizetype kUseDaysKept = 60;
// A day is kept this long after it was, even once the service has its total: counting on from a total that was dropped
// would start again from nothing, and the service would keep the old, larger one.
constexpr qint64 kUseDaysAfterTaken = 7;
constexpr int kUsesADayAtMost = 100000;

const QRegularExpression& projectId()
{
    static const QRegularExpression pattern(QStringLiteral("^[\\w.+-]{1,64}$"));
    return pattern;
}

QString hashOf(const QJsonObject& value)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(value).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1).toHex().left(16));
}

// Files and folders a person put there; the launcher's own (.index, hidden ones) are not packs.
int packsIn(const QString& folder)
{
    int count = 0;
    for (const QString& name : QDir(folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
        if (!name.startsWith(QLatin1Char('.')))
            ++count;
    }
    return std::min(count, 10000);
}

// A value in a Java properties file, or in OptiFine's own: key=value lines, with \ before a character that is meant as itself.
QString setting(const QString& path, const QString& key)
{
    QFile file(path);
    if (file.size() > 256 * 1024 || !file.open(QIODevice::ReadOnly))
        return {};
    const QString prefix = key + QLatin1Char('=');
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (!line.startsWith(prefix))
            continue;
        QString value;
        const QString raw = line.mid(prefix.size());
        for (qsizetype i = 0; i < raw.size(); ++i) {
            if (raw.at(i) == QLatin1Char('\\') && i + 1 < raw.size())
                ++i;
            value.append(raw.at(i));
        }
        return value.trimmed();
    }
    return {};
}

// The shader pack in use, by its Modrinth project, when it came from Modrinth through the launcher; "" otherwise.
QString activeShader(const QString& root)
{
    QString file;
    for (const char* name : { "config/iris.properties", "config/oculus.properties" }) {
        const QString path = QDir(root).filePath(QLatin1String(name));
        if (!QFileInfo::exists(path))
            continue;
        if (setting(path, QStringLiteral("enableShaders")).compare(QLatin1String("false"), Qt::CaseInsensitive) == 0)
            return {};
        file = setting(path, QStringLiteral("shaderPack"));
        break;
    }
    if (file.isEmpty()) {
        file = setting(QDir(root).filePath(QStringLiteral("optionsshaders.txt")), QStringLiteral("shaderPack"));
        if (file == QLatin1String("OFF") || file == QLatin1String("(internal)"))
            return {};
    }
    if (file.isEmpty())
        return {};
    const QDir index(QDir(root).filePath(QStringLiteral("shaderpacks/.index")));
    if (!index.exists())
        return {};
    const Metadata::ModStruct meta = Metadata::forFile(index, file);
    if (!meta.isValid() || meta.provider != ModPlatform::ResourceProvider::MODRINTH)
        return {};
    const QString project = meta.projectId.toString();
    return projectId().match(project).hasMatch() ? project : QString();
}

QString today()
{
    return QDate::currentDate().toString(Qt::ISODate);
}

// Lets go of the days that are done with: more than a week old and taken by the service as they stand. A day the
// service never took stays until it is (or until the PC has kept too many days), and a PC that has not reached the
// service in months keeps the last two of them.
void tidyUses(QJsonObject& days, QJsonObject& taken, const QString& now)
{
    const QDate today = QDate::fromString(now, Qt::ISODate);
    for (auto it = days.begin(); it != days.end();) {
        const QDate day = QDate::fromString(it.key(), Qt::ISODate);
        const bool old = !day.isValid() || (today.isValid() && day.daysTo(today) > kUseDaysAfterTaken);
        if (old && taken.value(it.key()) == it.value())
            it = days.erase(it);
        else
            ++it;
    }
    while (days.size() > kUseDaysKept)
        days.erase(days.begin());
    for (auto it = taken.begin(); it != taken.end();) {
        if (days.contains(it.key()))
            ++it;
        else
            it = taken.erase(it);
    }
}

// The names the launcher counts (API.md, "What can wait").
const QSet<QString>& useNames()
{
    static const QSet<QString> names{ QStringLiteral("discover.open"), QStringLiteral("discover.install"), QStringLiteral("pack.install"),
                                      QStringLiteral("pack.update"),   QStringLiteral("mod.update"),       QStringLiteral("wardrobe.skin"),
                                      QStringLiteral("wardrobe.cape"), QStringLiteral("friends.add"),      QStringLiteral("friends.join"),
                                      QStringLiteral("share.pack"),    QStringLiteral("import.done"),      QStringLiteral("fix.run"),
                                      QStringLiteral("sync.on"),       QStringLiteral("search.used"),      QStringLiteral("theme.light"),
                                      QStringLiteral("search.discover"),      QStringLiteral("search.library"),      QStringLiteral("search.settings"),
                                      QStringLiteral("search.palette"),
                                      QStringLiteral("search.none.discover"), QStringLiteral("search.none.library"), QStringLiteral("review.write"),
                                      QStringLiteral("comment.write"),        QStringLiteral("collection.open"),     QStringLiteral("world.share"),
                                      QStringLiteral("boost.on"),             QStringLiteral("profile.edit"),        QStringLiteral("profile.open"),
                                      QStringLiteral("stats.open"),           QStringLiteral("friends.open"),        QStringLiteral("wardrobe.open") };
    return names;
}

}  // namespace

QJsonObject describeInstance(const InstanceFacts& facts)
{
    QJsonObject out{ { QStringLiteral("instance"), facts.key },
                     { QStringLiteral("pack"), facts.pack.left(80) },
                     { QStringLiteral("minecraft"), facts.minecraft.left(32) },
                     { QStringLiteral("loader"), facts.loader.left(16) } };
    static const QRegularExpression loaderVersion(QStringLiteral("^[\\w.+-]{1,32}$"));
    if (loaderVersion.match(facts.loaderVersion).hasMatch())
        out.insert(QStringLiteral("loaderVersion"), facts.loaderVersion);
    if (!facts.source.isEmpty())
        out.insert(QStringLiteral("source"), facts.source);
    const QDateTime made = QFileInfo(facts.folder).birthTime();
    if (made.isValid() && made.toMSecsSinceEpoch() > 0 && made <= QDateTime::currentDateTime())
        out.insert(QStringLiteral("created"), static_cast<double>(made.toMSecsSinceEpoch()));

    // Only the mods a site can name, each once, in an order that does not change between two looks at the same folder.
    QList<ModRef> named;
    QSet<QString> seen;
    for (const ModRef& mod : facts.mods) {
        if ((mod.site != QLatin1String("modrinth") && mod.site != QLatin1String("curseforge")) || !projectId().match(mod.project).hasMatch())
            continue;
        const QString key = mod.site + QLatin1Char(':') + mod.project;
        if (seen.contains(key))
            continue;
        seen.insert(key);
        named.append(mod);
    }
    std::sort(named.begin(), named.end(), [](const ModRef& a, const ModRef& b) { return a.site != b.site ? a.site < b.site : a.project < b.project; });
    QJsonArray mods;
    for (const ModRef& mod : named) {
        if (mods.size() >= kModsAnInstance)
            break;
        mods.append(QJsonObject{ { QStringLiteral("site"), mod.site },
                                 { QStringLiteral("project"), mod.project },
                                 { QStringLiteral("version"), projectId().match(mod.version).hasMatch() ? mod.version : QString() },
                                 { QStringLiteral("title"), mod.title.trimmed().left(100) } });
    }
    out.insert(QStringLiteral("mods"), mods);
    out.insert(QStringLiteral("resourcepacks"), packsIn(QDir(facts.root).filePath(QStringLiteral("resourcepacks"))));
    out.insert(QStringLiteral("shaderpacks"), packsIn(QDir(facts.root).filePath(QStringLiteral("shaderpacks"))));
    out.insert(QStringLiteral("shader"), activeShader(facts.root));
    return out;
}

QJsonObject setupOfThisPc()
{
    QJsonObject out{ { QStringLiteral("osBuild"), QSysInfo::prettyProductName().trimmed().left(40) },
                     { QStringLiteral("ramGb"), static_cast<int>(std::clamp<double>(std::round(HardwareInfo::totalRamMiB() / 1024.0), 0, 4096)) },
                     { QStringLiteral("cores"), std::clamp(QThread::idealThreadCount(), 0, 1024) } };
    Runtime::DxgiAdapters adapters;
    const QList<Runtime::GpuAdapter> found = adapters.adapters();
    if (!found.isEmpty()) {
        switch (Runtime::analyzeAdapters(found).primaryVendor()) {
            case Runtime::GpuVendor::Nvidia:
                out.insert(QStringLiteral("gpu"), QStringLiteral("nvidia"));
                break;
            case Runtime::GpuVendor::Amd:
                out.insert(QStringLiteral("gpu"), QStringLiteral("amd"));
                break;
            case Runtime::GpuVendor::Intel:
                out.insert(QStringLiteral("gpu"), QStringLiteral("intel"));
                break;
            case Runtime::GpuVendor::Other:
                out.insert(QStringLiteral("gpu"), QStringLiteral("other"));
                break;
            case Runtime::GpuVendor::Unknown:
                break;
        }
    }
    return out;
}

bool PlayLedger::told(AccountStore& box, const QString& account)
{
    return box.note(account, QStringLiteral("help:shown")).toBool() || box.note(QStringLiteral("pc"), QStringLiteral("help:shown")).toBool();
}

PlayLedger::PlayLedger(Account* account, Later* later, std::function<bool(const QString&)> wanted, std::function<bool(const QString&)> helps,
                       std::function<bool(const QString&)> names, QObject* parent)
    : QObject(parent), m_service(account), m_later(later), m_wanted(std::move(wanted)), m_helps(std::move(helps)), m_names(std::move(names)), m_today(today), m_firstPlayed(firstPlayed)
{
    s_current = this;
    connect(m_service, &Account::meChanged, this, &PlayLedger::hearHeld);
    hearHeld();
    addSections();
    // What the PC is takes a moment to find out (the graphics cards are asked), so a worker does it, once.
    auto* finding = new QFutureWatcher<QJsonObject>(this);
    connect(finding, &QFutureWatcher<QJsonObject>::finished, this, [this, finding] {
        finding->deleteLater();
        if (m_setup.isEmpty())
            m_setup = finding->result();
        m_later->nudge();
    });
    finding->setFuture(QtConcurrent::run(setupOfThisPc));
}

PlayLedger::~PlayLedger()
{
    if (s_current == this)
        s_current = nullptr;
}

void PlayLedger::count(const QString& name, int times)
{
    if (s_current)
        s_current->used(name, times);
}

bool PlayLedger::newSearch(const QString& before, const QString& now)
{
    const QString was = before.trimmed().toLower();
    const QString is = now.trimmed().toLower();
    if (is.isEmpty() || is == was)
        return false;
    // Typed on, or taken back a letter: the same search.
    return was.isEmpty() || !(is.startsWith(was) || was.startsWith(is));
}

QString PlayLedger::accentUse(const QString& color)
{
    static const QList<QPair<QString, QString>> own{ { QStringLiteral("#b46cff"), QStringLiteral("portal") },
                                                     { QStringLiteral("#ff7fa8"), QStringLiteral("cherry") },
                                                     { QStringLiteral("#ff9a57"), QStringLiteral("copper") },
                                                     { QStringLiteral("#f2c14e"), QStringLiteral("glowstone") },
                                                     { QStringLiteral("#49d6bd"), QStringLiteral("prismarine") },
                                                     { QStringLiteral("#5ccbf5"), QStringLiteral("diamond") },
                                                     { QStringLiteral("#8198ff"), QStringLiteral("lapis") } };
    const QString wanted = color.trimmed().toLower();
    for (const auto& [hex, name] : own) {
        if (hex == wanted)
            return QStringLiteral("accent.") + name;
    }
    return QStringLiteral("accent.custom");
}

bool PlayLedger::knownUse(const QString& name)
{
    static const QRegularExpression accent(QStringLiteral("^accent\\.[a-z][a-z0-9-]{0,23}$"));
    // The same two lists as in the service (FAILED, REASONS and SOURCES in its stats.ts).
    static const QRegularExpression other(QStringLiteral("^(fail\\.(install|update|import|signin|join)\\.(network|server|missing|blocked|disk|full|damaged|refused|expired|version|other)"
                                                         "|from\\.(search|browse|front|home|collection|related|favorites|link))$"));
    return useNames().contains(name) || accent.match(name).hasMatch() || other.match(name).hasMatch();
}

QString PlayLedger::reasonOf(const QString& problem)
{
    static const QHash<QString, QString> reasons{
        { QStringLiteral("offline"), QStringLiteral("network") },     { QStringLiteral("rateLimited"), QStringLiteral("server") },
        { QStringLiteral("server"), QStringLiteral("server") },       { QStringLiteral("notFound"), QStringLiteral("missing") },
        { QStringLiteral("withdrawn"), QStringLiteral("missing") },   { QStringLiteral("missing"), QStringLiteral("missing") },
        { QStringLiteral("browser"), QStringLiteral("blocked") },     { QStringLiteral("inUse"), QStringLiteral("disk") },
        { QStringLiteral("noPermission"), QStringLiteral("disk") },   { QStringLiteral("disk"), QStringLiteral("disk") },
        { QStringLiteral("diskFull"), QStringLiteral("full") },       { QStringLiteral("hashMismatch"), QStringLiteral("damaged") },
        { QStringLiteral("refused"), QStringLiteral("refused") },     { QStringLiteral("expired"), QStringLiteral("expired") },
        { QStringLiteral("version"), QStringLiteral("version") },
    };
    return reasons.value(problem, QStringLiteral("other"));
}

void PlayLedger::failed(const QString& what, const QString& problem)
{
    count(QStringLiteral("fail.%1.%2").arg(what, reasonOf(problem)));
}

void PlayLedger::searched(const QString& where, const QString& before, const QString& now)
{
    if (!newSearch(before, now))
        return;
    count(QStringLiteral("search.used"));
    count(QStringLiteral("search.") + where);
}

void PlayLedger::used(const QString& name, int times)
{
    const QString account = m_service->id();
    if (times <= 0 || account.isEmpty() || !knownUse(name) || !m_helps(account))
        return;
    QJsonObject days = m_service->box().note(account, usesNote()).toObject();
    const QString day = m_today();
    QJsonObject counts = days.value(day).toObject();
    counts.insert(name, std::min(counts.value(name).toInt() + times, kUsesADayAtMost));
    days.insert(day, counts);
    QJsonObject taken = m_service->box().note(account, usesTakenNote()).toObject();
    tidyUses(days, taken, day);
    m_service->box().setNote(account, usesNote(), days);
    m_service->box().setNote(account, usesTakenNote(), taken.isEmpty() ? QJsonValue() : QJsonValue(taken));
    m_later->nudge();
}

void PlayLedger::describe(const QString& account, const QJsonObject& instance)
{
    const QString key = instance.value(QStringLiteral("instance")).toString();
    if (key.isEmpty() || !m_wanted(account))
        return;
    QJsonObject pending = m_service->box().note(account, pendingNote()).toObject();
    if (m_service->box().note(account, describedNote()).toObject().value(key).toString() == hashOf(instance)) {
        // As the service has it: anything older that still waited is not needed either.
        if (pending.contains(key)) {
            pending.remove(key);
            m_service->box().setNote(account, pendingNote(), pending.isEmpty() ? QJsonValue() : QJsonValue(pending));
        }
        return;
    }
    pending.insert(key, instance);
    while (pending.size() > kInstancesWaitingAtMost)
        pending.erase(pending.begin());
    m_service->box().setNote(account, pendingNote(), pending);
    m_later->nudge();
}

void PlayLedger::clearInstances(const QString& account)
{
    m_service->box().setNote(account, pendingNote(), QJsonValue());
}

void PlayLedger::clearHelp(const QString& account)
{
    for (const QString& note : { usesNote(), usesTakenNote(), usesKeyNote(), startsNote(), stepsNote(), cardNote(), setupDayNote() })
        m_service->box().setNote(account, note, QJsonValue());
    m_held.clear();
    m_refused.clear();
}

void PlayLedger::clearNames(const QString& account)
{
    m_service->box().setNote(account, cardNote(), QJsonValue());
    QJsonArray starts = m_service->box().note(account, startsNote()).toArray();
    if (starts.isEmpty())
        return;
    for (qsizetype i = 0; i < starts.size(); ++i) {
        QJsonObject one = starts.at(i).toObject();
        one.remove(QStringLiteral("cpu"));
        one.remove(QStringLiteral("gpu"));
        starts.replace(i, one);
    }
    m_service->box().setNote(account, startsNote(), starts);
}

void PlayLedger::clearSources(const QString& account)
{
    QJsonArray starts = m_service->box().note(account, startsNote()).toArray();
    if (starts.isEmpty())
        return;
    for (qsizetype i = 0; i < starts.size(); ++i) {
        QJsonObject one = starts.at(i).toObject();
        one.remove(QStringLiteral("source"));
        starts.replace(i, one);
    }
    m_service->box().setNote(account, startsNote(), starts);
}

void PlayLedger::hearHeld()
{
    const QString who = m_service->id();
    const QString said = m_service->me().value(QStringLiteral("pc")).toString();
    const bool named = m_names(who);
    // The copy of the account here is older than what was sent since, so only something new in it counts. Another
    // account, or none, starts over.
    if (who != m_heardOf || said != m_heard) {
        m_held = said;
        m_refused.clear();
    } else if (m_named && !named) {
        // The service let go of the PC along with its names, and gets it again without them.
        m_held.clear();
    }
    m_heardOf = who;
    m_heard = said;
    m_named = named;
}

void PlayLedger::setParts(const PcParts& parts)
{
    m_parts = parts;
    m_partsKnown = true;
}

void PlayLedger::findParts()
{
    if (m_partsAsked || m_partsKnown)
        return;
    m_partsAsked = true;
    auto* finding = new QFutureWatcher<PcParts>(this);
    connect(finding, &QFutureWatcher<PcParts>::finished, this, [this, finding] {
        finding->deleteLater();
        if (!m_partsKnown)
            setParts(finding->result());
        m_later->nudge();
    });
    finding->setFuture(QtConcurrent::run(partsOfThisPc));
}

QJsonObject PlayLedger::setupNow(const QString& account)
{
    if (m_setup.isEmpty())
        return {};
    const bool names = m_names(account);
    if (names && !m_partsKnown) {
        // Asked for only now: nobody looks up what a part is called without a yes to it.
        findParts();
        return {};
    }
    QJsonObject now = m_setup;
    // The screens are only known on the window's thread, and they change: asked as it is sent.
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        const QList<QScreen*> screens = QGuiApplication::screens();
        if (!now.contains(QStringLiteral("displays")))
            now.insert(QStringLiteral("displays"), static_cast<int>(std::min<qsizetype>(screens.size(), 16)));
        if (QScreen* primary = QGuiApplication::primaryScreen(); primary && !now.contains(QStringLiteral("scale"))) {
            const double scale = std::round(primary->devicePixelRatio() * 100) / 100;
            if (scale >= 0.25 && scale <= 8)
                now.insert(QStringLiteral("scale"), scale);
        }
    }
    if (const QString version = launcherVersion(); !version.isEmpty())
        now.insert(QStringLiteral("launcher"), version);
    if (names) {
        if (!m_parts.cpu.isEmpty())
            now.insert(QStringLiteral("cpu"), m_parts.cpu);
        const QString used = m_service->box().note(account, cardNote()).toString();
        QJsonArray cards;
        for (const GraphicsCard& card : m_parts.cards) {
            if (card.name.isEmpty())
                continue;
            QJsonObject one{ { QStringLiteral("name"), card.name } };
            if (card.name == used)
                one.insert(QStringLiteral("used"), true);
            if (!cards.contains(one))
                cards.append(one);
        }
        if (!cards.isEmpty())
            now.insert(QStringLiteral("gpus"), cards);
    }
    if (hasInstances() && !m_service->box().note(account, stepsNote()).toObject().contains(QStringLiteral("instance")))
        step(account, QStringLiteral("instance"));
    // Written down while the PC's clock stood wrong: what happened stays, the moment is not to be had any more. The
    // service refuses a PC with a moment that cannot be, so it would never be seen again. One that seems to be still to
    // come is left alone: it may be right and the clock behind, and the service knows what time it is.
    if (const qint64 wall = QDateTime::currentMSecsSinceEpoch(); wall >= kFirstMoment) {
        QJsonObject steps = m_service->box().note(account, stepsNote()).toObject();
        bool wrong = false;
        for (const QString& name : { QStringLiteral("instance"), QStringLiteral("play"), QStringLiteral("up") }) {
            if (const double at = steps.value(name).toDouble(); steps.contains(name) && at < kFirstMoment) {
                steps.insert(name, static_cast<double>(wall));
                wrong = true;
            }
        }
        if (wrong)
            m_service->box().setNote(account, stepsNote(), steps);
    }
    // Somebody who said yes after they had played has played: the service must not take them for stuck. Asked only until
    // Portal has seen them press Play itself: from then on it knows better how far they got.
    const QJsonObject got = m_service->box().note(account, stepsNote()).toObject();
    if (!got.contains(QStringLiteral("play")) && !got.contains(QStringLiteral("stopped")) && !got.contains(QStringLiteral("up"))) {
        if (const qint64 first = m_firstPlayed(); first > 0) {
            step(account, QStringLiteral("play"), first);
            step(account, QStringLiteral("up"), first);
        }
    }
    // Said when it is empty too: nothing done yet is not the same as a launcher that does not say.
    now.insert(QStringLiteral("steps"), m_service->box().note(account, stepsNote()).toObject());
    now.insert(QStringLiteral("tag"), hashOf(now));
    return now;
}

qint64 PlayLedger::firstUp(const QList<Portal::Home::Session>& sessions, qint64 now)
{
    qint64 first = 0;
    for (const auto& session : sessions) {
        // The same line as for a start (PlayStats::countStart): one that crashed or was stopped within a minute never came up.
        const bool up = session.seconds >= 60 || session.ended == QLatin1String("closed");
        // One from a day the PC's clock was wrong says that a game came up, not when.
        if (up && session.start >= kFirstMoment && session.start <= now)
            first = first == 0 ? session.start : std::min(first, session.start);
    }
    return first;
}

void PlayLedger::step(const QString& account, const QString& name, qint64 at)
{
    if (account.isEmpty() || !m_helps(account))
        return;
    QJsonObject steps = m_service->box().note(account, stepsNote()).toObject();
    const bool up = name == QLatin1String("up");
    if (steps.contains(name) && !(up && steps.contains(QStringLiteral("stopped"))))
        return;
    if (!steps.contains(name))
        steps.insert(name, static_cast<double>(at > 0 ? at : QDateTime::currentMSecsSinceEpoch()));
    if (up)
        steps.remove(QStringLiteral("stopped"));
    m_service->box().setNote(account, stepsNote(), steps);
}

void PlayLedger::stoppedAt(const QString& account, const QString& why)
{
    if (account.isEmpty() || why.isEmpty() || !m_helps(account))
        return;
    QJsonObject steps = m_service->box().note(account, stepsNote()).toObject();
    if (steps.contains(QStringLiteral("up")))
        return;
    steps.insert(QStringLiteral("stopped"), why);
    m_service->box().setNote(account, stepsNote(), steps);
}

void PlayLedger::usedCard(const QString& account, const QString& name)
{
    if (!name.isEmpty() && m_names(account))
        m_service->box().setNote(account, cardNote(), name);
}

QJsonObject PlayLedger::withPc(const QString& account, QJsonObject one) const
{
    const auto say = [&one](const QString& what, const QJsonValue& value) {
        if (!one.contains(what))
            one.insert(what, value);
    };
    if (const int ram = m_setup.value(QStringLiteral("ramGb")).toInt(); ram > 0)
        say(QStringLiteral("ramGb"), ram);
    if (const QString os = systemName(); !os.isEmpty())
        say(QStringLiteral("os"), os);
    if (const QString version = launcherVersion(); !version.isEmpty())
        say(QStringLiteral("launcher"), version);
    if (!m_names(account)) {
        one.remove(QStringLiteral("cpu"));
        one.remove(QStringLiteral("gpu"));
        return one;
    }
    if (!m_parts.cpu.isEmpty())
        say(QStringLiteral("cpu"), m_parts.cpu);
    // Of several, a game that was gone before it could be looked at does not say which it used, and none is guessed.
    if (m_parts.cards.size() == 1 && !m_parts.cards.first().name.isEmpty())
        say(QStringLiteral("gpu"), m_parts.cards.first().name);
    return one;
}

void PlayLedger::start(const QString& account, const QJsonObject& said)
{
    if (account.isEmpty() || !m_helps(account))
        return;
    const QJsonObject one = withPc(account, said);
    QJsonArray starts = m_service->box().note(account, startsNote()).toArray();
    starts.append(one);
    while (starts.size() > kStartsWaitingAtMost)
        starts.removeFirst();
    m_service->box().setNote(account, startsNote(), starts);
    m_later->nudge();
}

void PlayLedger::amendStart(const QString& account, const QString& id, const QJsonObject& more)
{
    QJsonArray starts = m_service->box().note(account, startsNote()).toArray();
    for (qsizetype i = 0; i < starts.size(); ++i) {
        QJsonObject one = starts.at(i).toObject();
        if (one.value(QStringLiteral("id")).toString() != id)
            continue;
        for (auto it = more.constBegin(); it != more.constEnd(); ++it)
            one.insert(it.key(), it.value());
        starts.replace(i, one);
        m_service->box().setNote(account, startsNote(), starts);
        return;
    }
}

void PlayLedger::forget(const QString& account)
{
    clearInstances(account);
    clearHelp(account);
    m_service->box().setNote(account, describedNote(), QJsonValue());
}

void PlayLedger::addSections()
{
    Later::Section instances;
    instances.name = QStringLiteral("instances");
    instances.take = [this](const QString& account) -> QJsonValue {
        if (!m_wanted(account))
            return {};
        const QJsonObject pending = m_service->box().note(account, pendingNote()).toObject();
        QJsonArray now;
        qsizetype bytes = 0;
        for (auto it = pending.constBegin(); it != pending.constEnd() && now.size() < kInstancesAtOnce; ++it) {
            const qsizetype size = QJsonDocument(it.value().toObject()).toJson(QJsonDocument::Compact).size();
            if (!now.isEmpty() && bytes + size > kInstanceBytesAtOnce)
                break;
            bytes += size;
            now.append(it.value());
        }
        return now;
    };
    instances.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        const QString error = said.value(QStringLiteral("error")).toString();
        if (Later::notNow(error))
            return;
        QHash<int, QString> why;
        for (const auto& value : said.value(QStringLiteral("rejected")).toArray())
            why.insert(value.toObject().value(QStringLiteral("index")).toInt(), value.toObject().value(QStringLiteral("why")).toString());
        QJsonObject pending = m_service->box().note(account, pendingNote()).toObject();
        QJsonObject described = m_service->box().note(account, describedNote()).toObject();
        const QJsonArray list = sent.toArray();
        for (int i = 0; i < list.size(); ++i) {
            const QString reason = why.value(i);
            if (error.isEmpty() && Later::notNow(reason))
                continue;
            const QJsonObject one = list.at(i).toObject();
            const QString key = one.value(QStringLiteral("instance")).toString();
            // Described again while the round was out: the newer one waits for the next.
            if (pending.value(key) == one)
                pending.remove(key);
            // Taken, or refused for good as it is: either way this one is not sent again until the instance changes.
            if (error.isEmpty())
                described.insert(key, hashOf(one));
        }
        m_service->box().setNote(account, pendingNote(), pending.isEmpty() ? QJsonValue() : QJsonValue(pending));
        m_service->box().setNote(account, describedNote(), described.isEmpty() ? QJsonValue() : QJsonValue(described));
    };
    m_later->add(instances);

    Later::Section uses;
    uses.name = QStringLiteral("uses");
    // Each day goes as its total so far, oldest first, only while the total is more than the service last took.
    uses.take = [this](const QString& account) -> QJsonValue {
        if (!m_helps(account) || !told(m_service->box(), account))
            return {};
        const QJsonObject days = m_service->box().note(account, usesNote()).toObject();
        const QJsonObject taken = m_service->box().note(account, usesTakenNote()).toObject();
        QString key = m_service->box().note(account, usesKeyNote()).toString();
        if (key.isEmpty()) {
            key = QString::number(QRandomGenerator::system()->generate64(), 16);
            m_service->box().setNote(account, usesKeyNote(), key);
        }
        QJsonArray now;
        for (auto it = days.constBegin(); it != days.constEnd() && now.size() < kUseDaysAtOnce; ++it) {
            if (it.value().toObject().isEmpty() || taken.value(it.key()) == it.value())
                continue;
            const QByteArray part = QCryptographicHash::hash((key + it.key()).toUtf8(), QCryptographicHash::Sha256).toHex().left(8);
            now.append(QJsonObject{ { QStringLiteral("day"), it.key() }, { QStringLiteral("counts"), it.value() }, { QStringLiteral("part"), QString::fromLatin1(part) } });
        }
        return now;
    };
    uses.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        if (Later::notNow(said.value(QStringLiteral("error")).toString()))
            return;
        QSet<int> later;
        for (const auto& value : said.value(QStringLiteral("rejected")).toArray()) {
            if (Later::notNow(value.toObject().value(QStringLiteral("why")).toString()))
                later.insert(value.toObject().value(QStringLiteral("index")).toInt());
        }
        // Taken, or refused for good as it stands: the day is not sent again until its total grows. What was counted
        // while the round was out makes the total differ from what was sent, so it goes in the next round.
        QJsonObject days = m_service->box().note(account, usesNote()).toObject();
        QJsonObject taken = m_service->box().note(account, usesTakenNote()).toObject();
        const QJsonArray list = sent.toArray();
        for (int i = 0; i < list.size(); ++i) {
            if (later.contains(i))
                continue;
            const QJsonObject one = list.at(i).toObject();
            const QString day = one.value(QStringLiteral("day")).toString();
            if (days.contains(day))
                taken.insert(day, one.value(QStringLiteral("counts")));
        }
        tidyUses(days, taken, m_today());
        m_service->box().setNote(account, usesNote(), days.isEmpty() ? QJsonValue() : QJsonValue(days));
        m_service->box().setNote(account, usesTakenNote(), taken.isEmpty() ? QJsonValue() : QJsonValue(taken));
    };
    m_later->add(uses);

    Later::Section setup;
    setup.name = QStringLiteral("setup");
    // Sent while the service has another one of this sign-in, or none: whether anything was played or not.
    setup.take = [this](const QString& account) -> QJsonValue {
        if (m_service->me().isEmpty() || !m_helps(account) || !told(m_service->box(), account))
            return {};
        // A service from before it said which PC it has gets it once a day.
        const bool says = m_service->me().contains(QStringLiteral("pc"));
        if (!says && m_service->box().note(account, setupDayNote()).toString() == m_today())
            return {};
        const QJsonObject now = setupNow(account);
        const QString tag = now.value(QStringLiteral("tag")).toString();
        if (now.isEmpty() || (says && (tag == m_held || tag == m_refused)))
            return {};
        return now;
    };
    setup.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QString error = answer.toObject().value(QStringLiteral("error")).toString();
        // Not now: with a later round, and not at once again.
        if (Later::notNow(error)) {
            m_askAgainAt = QDateTime::currentMSecsSinceEpoch() + kOfferAgainAfter;
            return;
        }
        // Kept; or refused for good, and then this one is not offered again until something about it changes.
        const QString tag = sent.toObject().value(QStringLiteral("tag")).toString();
        (error.isEmpty() ? m_held : m_refused) = tag;
        m_service->box().setNote(account, setupDayNote(), m_today());
    };
    // The first one goes soon after the sign-in, or after the yes. A change goes with the next round.
    setup.soon = [this, take = setup.take](const QString& account) {
        return m_held.isEmpty() && m_service->me().contains(QStringLiteral("pc")) && QDateTime::currentMSecsSinceEpoch() >= m_askAgainAt && !take(account).isNull();
    };
    m_later->add(setup);

    Later::Section starts;
    starts.name = QStringLiteral("starts");
    starts.take = [this](const QString& account) -> QJsonValue {
        // A service that does not count them yet is not sent any; they wait.
        if (!m_helps(account) || !told(m_service->box(), account) || !m_service->me().contains(QStringLiteral("pc")))
            return {};
        const bool names = m_names(account);
        QJsonArray now;
        for (const auto& value : m_service->box().note(account, startsNote()).toArray()) {
            if (now.size() >= kStartsAtOnce)
                break;
            QJsonObject one = value.toObject();
            if (!names) {
                one.remove(QStringLiteral("cpu"));
                one.remove(QStringLiteral("gpu"));
            }
            if (!m_wanted(account))
                one.remove(QStringLiteral("source"));
            now.append(one);
        }
        return now;
    };
    starts.done = [this](const QString& account, const QJsonValue& sent, const QJsonValue& answer) {
        const QJsonObject said = answer.toObject();
        if (Later::notNow(said.value(QStringLiteral("error")).toString()))
            return;
        QSet<QString> gone;
        for (const auto& one : sent.toArray())
            gone.insert(one.toObject().value(QStringLiteral("id")).toString());
        for (const auto& value : said.value(QStringLiteral("rejected")).toArray()) {
            if (Later::notNow(value.toObject().value(QStringLiteral("why")).toString()))
                gone.remove(value.toObject().value(QStringLiteral("id")).toString());
        }
        QJsonArray left;
        for (const auto& one : m_service->box().note(account, startsNote()).toArray()) {
            if (!gone.contains(one.toObject().value(QStringLiteral("id")).toString()))
                left.append(one);
        }
        m_service->box().setNote(account, startsNote(), left.isEmpty() ? QJsonValue() : QJsonValue(left));
    };
    m_later->add(starts);
}

}  // namespace PortalAccount
