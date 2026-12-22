// SPDX-License-Identifier: GPL-3.0-only
#include "HelpDesk.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>

#include "FileSystem.h"
#include "FriendsManifest.h"
#include "FriendsSharing.h"
#include "HardwareInfo.h"
#include "InstanceContentFacts.h"
#include "InstanceHealth.h"
#include "InstanceItem.h"
#include "InstancePerformance.h"
#include "InstanceSettings.h"
#include "NoticesBackend.h"
#include "PackCrew.h"
#include "ShellLibrary.h"
#include "ShellStore.h"
#include "ShellWindow.h"
#include "minecraft/GameOptions.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/runtime/GpuAdapters.h"
#include "minecraft/runtime/LaunchStore.h"
#include "onboarding/Hardware.h"
#include "portalaccount/Account.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "portalsocial/PlayerLog.h"
#include "portalsocial/RunNotes.h"
#include "settings/SettingsObject.h"

namespace Portal {

using namespace PortalSocial;
using PortalAccount::Reply;
using PortalAccount::Service;

namespace {

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

bool isWord(const QString& text)
{
    static const QRegularExpression word(QStringLiteral("^[A-Za-z0-9_-]{4,64}$"));
    return word.match(text).hasMatch();
}

QString textOf(const QString& path, qint64 most)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.read(most)) : QString();
}

QString gigabytes(int mb)
{
    const double gb = mb / 1024.0;
    return HelpDesk::tr("%1 GB").arg(QString::number(gb, 'f', std::abs(gb - qRound(gb)) < 0.05 ? 0 : 1));
}

// "21.0.7" is 21 and "1.8.0_402" is 8.
int javaMajor(const QString& version)
{
    const int first = version.section(QLatin1Char('.'), 0, 0).toInt();
    return first == 1 ? version.section(QLatin1Char('.'), 1, 1).toInt() : first;
}

QString shaderNow(const QString& game)
{
    const QString iris = textOf(game + str("/config/iris.properties"), 64 * 1024);
    if (!iris.isEmpty())
        return ContentFacts::irisShader(iris);
    return ContentFacts::optifineShader(textOf(game + str("/optionsshaders.txt"), 64 * 1024));
}

// Everything that takes a file or a question to the system. For a worker.
struct Measured {
    HelpReport report;
    // What the crash report named: a mod's id or the name of its file.
    QStringList suspects;
};
Measured measure(HelpReport report, const QString& instanceId, const QString& root, bool running, const QString& game, double played, const QString& launches)
{
    Measured out;
    RunNotes notes(root);
    notes.gather(running);
    const RunSum ran = lastRuns(notes.runs());
    report.played = std::min(ran.minutes, 6000);
    report.fps = std::min(ran.fps, 2000);
    report.low = std::min(ran.lowFps, 2000);
    report.pauses = std::min(ran.pauses, 100000);
    report.collecting = std::min(ran.memoryPauses, report.pauses);
    report.longest = ran.longestMs;
    const Onboarding::Hardware pc = Onboarding::readHardware();
    report.processor = plainWords(pc.cpu);
    report.threads = pc.threads;
    report.memory = static_cast<int>(pc.memoryMb);
#ifdef Q_OS_WIN
    ::Runtime::DxgiAdapters asked;
    for (const ::Runtime::GpuAdapter& adapter : asked.adapters()) {
        const QString name = plainWords(adapter.name);
        if (::Runtime::classifyAdapter(adapter) != ::Runtime::AdapterKind::Software && !name.isEmpty() && !report.chips.contains(name))
            report.chips.append(name);
    }
#else
    if (!pc.gpu.isEmpty())
        report.chips.append(plainWords(pc.gpu));
#endif
    readGameOptions(textOf(game + str("/options.txt"), 512 * 1024), &report);
    report.shader = !shaderNow(game).isEmpty();
    report.start = InstancePerformance::factsFrom(::Runtime::LaunchStore(launches).recent(instanceId)).startupSeconds;
    if (played > 0) {
        const QFileInfo log(game + str("/logs/latest.log"));
        if (log.exists() && static_cast<double>(log.lastModified().toMSecsSinceEpoch()) >= played - 60000)
            report.used = chipNamedIn(textOf(log.absoluteFilePath(), 1536 * 1024));
        const QVariantMap crash = InstanceHealth::lastCrashOf(game, played, {});
        const QString kind = crash.value(str("kind")).toString();
        report.ended = crash.isEmpty()                             ? str("fine")
                       : kind == QLatin1String("memory")           ? str("memory")
                       : kind == QLatin1String("nativeMemory")     ? str("system")
                       : kind == QLatin1String("driver")           ? str("graphics")
                       : kind == QLatin1String("java")             ? str("java")
                       : kind.isEmpty() || kind == QLatin1String("exception") ? str("crash")
                                                                   : str("mods");
        for (const char* key : { "culpritFile", "suspect" }) {
            if (const QString named = crash.value(str(key)).toString(); !named.isEmpty())
                out.suspects.append(named);
        }
    }
    out.report = report;
    return out;
}

// "fabric-api" and "fabric_api-0.92.jar" are about the same mod.
QString bare(const QString& name)
{
    QString out;
    for (const QChar letter : name.toLower()) {
        if (letter.isLetterOrNumber())
            out.append(letter);
    }
    return out;
}

void nameSuspects(const QStringList& suspects, const QList<SnapshotFile>& files, HelpReport* report)
{
    for (const QString& suspect : suspects) {
        const QString wanted = bare(suspect.endsWith(QLatin1String(".jar")) ? suspect.chopped(4) : suspect);
        if (wanted.size() < 3)
            continue;
        const auto file = std::find_if(files.cbegin(), files.cend(), [&](const SnapshotFile& one) { return bare(one.rel.section(QLatin1Char('/'), -1)).startsWith(wanted); });
        if (file == files.cend())
            continue;
        if (file->projectId.isEmpty()) {
            report->otherSuspects = 1;
        } else if (const QString project = str("m:") + file->projectId; !report->suspects.contains(project)) {
            report->suspects.append(project);
        }
    }
}

}  // namespace

HelpDesk* HelpDesk::of(Window* window)
{
    PackCrew* crew = PackCrew::of(window);
    if (!crew)
        return nullptr;
    if (auto* there = window->findChild<HelpDesk*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new HelpDesk(window, window->library(), crew);
}

HelpDesk::HelpDesk(Window* window, Library* library, PackCrew* crew) : QObject(window), m_window(window), m_library(library), m_crew(crew)
{
    connect(crew, &PackCrew::lettersRead, this, &HelpDesk::read);
    // The names of mods come from there.
    connect(crew, &PackCrew::changed, this, [this] {
        if (m_letters.isEmpty())
            return;
        ++m_revision;
        emit changed();
    });
    connect(crew, &PackCrew::told, this, [this](const QString&, const QString& what, const QString& problem) {
        if (what == QLatin1String("right") && !m_righting.isEmpty())
            mark(std::exchange(m_righting, {}), problem.isEmpty() ? str("done") : str("failed"), problem);
    });
    if (NoticeCentre* centre = NoticeCentre::get()) {
        connect(centre, &NoticeCentre::acted, this, [this](const QString& action, const QString&) {
            static const QString show = QStringLiteral("help.show:");
            if (action.startsWith(show) && (!Window::active() || Window::active() == m_window))
                emit showWanted(action.mid(show.size()));
        });
    }
    if (Service::available()) {
        connect(Service::get(), &Service::stateChanged, this, [this] {
            if (Service::get()->signedIn())
                return;
            m_letters.clear();
            m_ready.clear();
            m_here.clear();
            ++m_revision;
            emit changed();
        });
    }
}

bool HelpDesk::available() const
{
    return m_lab || (Service::available() && Service::get()->signedIn());
}

QString HelpDesk::nameOf(const QString& project) const
{
    const QString title = m_crew->titleOf(project.section(QLatin1Char(':'), 1));
    return title.isEmpty() ? tr("a mod") : title;
}

const HelpDesk::Letter* HelpDesk::find(const QString& id) const
{
    const auto it = std::find_if(m_letters.cbegin(), m_letters.cend(), [&](const Letter& one) { return one.id == id; });
    return it == m_letters.cend() ? nullptr : &*it;
}

QString HelpDesk::instanceFor(const Letter& one) const
{
    // Which instance it was sent from is known to this PC only.
    const QString kept = m_library->store()->value(str("help.") + one.id).toString();
    if (!kept.isEmpty() && m_library->itemFor(kept))
        return kept;
    Sharing* packs = Sharing::forWindow(m_window);
    const auto* pack = packs && !one.share.isEmpty() ? qobject_cast<SharedPack*>(packs->byId(one.share)) : nullptr;
    return pack ? pack->instanceId() : QString();
}

// ---------------------------------------------------------------------------
// Letters

void HelpDesk::read(const QJsonArray& letters)
{
    QList<Letter> next;
    QStringList projects;
    for (const QJsonValue& value : letters) {
        const QJsonObject from = value.toObject();
        Letter one;
        one.id = from.value(str("id")).toString();
        // A question about how it runs concerns whoever is asked.
        one.ask = from.value(str("kind")).toString() == QLatin1String("ask");
        one.compare = from.value(str("compare")).toBool();
        one.mine = from.value(str("mine")).toBool() != one.ask;
        const QJsonObject other = from.value(str("other")).toObject();
        one.other = other.value(str("id")).toString();
        one.otherName = other.value(str("name")).toString();
        one.at = from.value(str("at")).toDouble();
        one.share = from.value(str("share")).toString();
        one.name = from.value(str("name")).toString().left(80);
        one.report = HelpReport::read(from.value(str("report")).toObject());
        one.answered = from.value(str("answered")).toDouble();
        one.fixes = HelpFix::read(from.value(str("fixes")).toArray());
        if (!isWord(one.id) || one.other.isEmpty())
            continue;
        for (const QStringList& list : { one.report.more, one.report.less, one.report.off, one.report.apart, one.report.suspects }) {
            for (const QString& project : list) {
                if (project.startsWith(QLatin1String("m:")))
                    projects.append(project.mid(2));
            }
        }
        next.append(one);
    }
    std::sort(next.begin(), next.end(), [](const Letter& a, const Letter& b) { return a.at > b.at; });
    for (const Letter& one : std::as_const(m_letters)) {
        if (std::none_of(next.cbegin(), next.cend(), [&](const Letter& other) { return other.id == one.id; })) {
            NoticeCentre::settle(str("help.") + one.id);
            m_library->store()->setValue(str("help.") + one.id, QJsonValue());
        }
    }
    m_letters = next;
    ++m_revision;
    emit changed();
    if (!projects.isEmpty())
        m_crew->nameThem(projects);
    for (const Letter& one : std::as_const(m_letters))
        announce(one);
}

void HelpDesk::announce(const Letter& one) const
{
    const QString key = str("help.") + one.id;
    const QString pack = one.name.isEmpty() ? tr("a pack") : one.name;
    Notices::Notice notice;
    notice.key = key;
    notice.act = Notices::Act::Answer;
    notice.weight = Notices::Weight::Soon;
    notice.person = one.otherName;
    notice.action = str("help.show:") + one.id;
    notice.button = tr("Take a look");
    if (one.compare && one.ask && one.mine) {
        notice.stamp = str("asked");
        notice.title = tr("%1 would like to know how %2 runs for you").arg(one.otherName, pack);
        notice.detail = tr("It helps them find out why it runs badly for somebody else. You choose what they see.");
    } else if (one.compare && !one.ask && !one.mine && calledFor(one)) {
        notice.stamp = str("compared");
        notice.act = Notices::Act::See;
        notice.title = tr("%1 showed you how %2 runs").arg(one.otherName, pack);
        notice.detail = tr("Portal compares it with the PC it runs badly on.");
    } else if (one.compare) {
        NoticeCentre::settle(key);
        return;
    } else if (one.ask && one.mine) {
        notice.stamp = str("asked");
        notice.title = tr("%1 would like to help with %2").arg(one.otherName, pack);
        notice.detail = tr("You choose what they see about how it runs on your PC.");
    } else if (!one.ask && !one.mine && one.answered <= 0) {
        notice.stamp = str("help");
        notice.title = tr("%1 asks you for help with %2").arg(one.otherName, pack);
        notice.detail = tr("Portal compares it with yours and names the likely cause.");
    } else if (!one.ask && one.mine && one.answered > 0) {
        notice.stamp = QString::number(one.answered, 'f', 0);
        notice.act = one.fixes.isEmpty() ? Notices::Act::See : Notices::Act::Fix;
        notice.title = one.fixes.isEmpty() ? tr("%1 looked at %2").arg(one.otherName, pack) : tr("%1 may have found it for %2").arg(one.otherName, pack);
        notice.detail = one.fixes.isEmpty() ? tr("They found nothing Portal could change for you.") : tr("Nothing changes until you say so.");
    } else {
        NoticeCentre::settle(key);
        return;
    }
    NoticeCentre::tell(notice);
}

QString HelpDesk::words(const HelpFix& fix) const
{
    if (fix.what == QLatin1String("pack"))
        return tr("Bring the pack back to how everybody has it");
    if (fix.what == QLatin1String("chip"))
        return tr("Run the game on the faster graphics chip");
    if (fix.what == QLatin1String("java"))
        return tr("Let Portal choose the Java that fits");
    if (fix.what == QLatin1String("memory"))
        return tr("Let the game take %1").arg(gigabytes(fix.to.toInt()));
    if (fix.what == QLatin1String("render"))
        return tr("See %1 chunks far").arg(fix.to.toInt());
    if (fix.what == QLatin1String("simulation"))
        return tr("Keep %1 chunks alive").arg(fix.to.toInt());
    if (fix.what == QLatin1String("off"))
        return tr("Switch %1 off").arg(nameOf(fix.to.toString()));
    return tr("Switch the shader off");
}

QList<const HelpDesk::Letter*> HelpDesk::comparisons(const Letter& one) const
{
    QList<const Letter*> out;
    if (one.mine || one.ask || one.compare || one.share.isEmpty())
        return out;
    for (const Letter& other : m_letters) {
        // Asked by this player: their question, or the answer to it.
        if (other.compare && !other.mine && other.share == one.share && other.other != one.other)
            out.append(&other);
    }
    return out;
}

const HelpDesk::Letter* HelpDesk::calledFor(const Letter& one) const
{
    if (!one.compare || one.mine)
        return nullptr;
    const auto it = std::find_if(m_letters.cbegin(), m_letters.cend(), [&](const Letter& other) { return !other.compare && !other.mine && !other.ask && other.share == one.share && other.other != one.other; });
    return it == m_letters.cend() ? nullptr : &*it;
}

QVariantList HelpDesk::comparable(const QString& id) const
{
    const Letter* one = find(id);
    if (!one || one->mine || one->ask || one->compare || one->share.isEmpty())
        return {};
    QStringList asked{ one->other };
    for (const Letter* other : comparisons(*one))
        asked.append(other->other);
    QVariantList out;
    for (const QVariant& person : friendsFor(instanceFor(*one))) {
        if (!asked.contains(person.toMap().value(str("id")).toString()))
            out.append(person);
    }
    return out;
}

QVariantList HelpDesk::seenBy(const QString& instanceId) const
{
    QVariantList out;
    for (const Letter& one : m_letters) {
        if (one.mine && !one.ask && instanceFor(one) == instanceId)
            out.append(QVariantMap{ { str("id"), one.id }, { str("name"), one.otherName }, { str("at"), one.at }, { str("answered"), one.answered }, { str("compare"), one.compare } });
    }
    return out;
}

QVariantMap HelpDesk::letter(const QString& id) const
{
    const Letter* one = find(id);
    if (!one)
        return {};
    const NameOf name = [this](const QString& project) { return nameOf(project); };
    QVariantList lines;
    for (const HelpLine& line : helpLines(one->report, name))
        lines.append(QVariantMap{ { str("group"), line.group }, { str("text"), line.text } });
    QVariantList causes;
    QVariantList others;
    if (!one->mine && !one->ask && !one->compare) {
        QList<HelpReport> compared;
        for (const Letter* other : comparisons(*one)) {
            QVariantList said;
            for (const HelpLine& line : helpLines(other->report, name))
                said.append(line.text);
            others.append(QVariantMap{ { str("id"), other->id }, { str("name"), other->otherName }, { str("uuid"), dashedUuid(other->other) }, { str("waiting"), other->ask }, { str("how"), other->ask || !saysHow(other->report) ? QString() : runsWell(other->report) ? str("well") : str("trouble") }, { str("lines"), said } });
            if (!other->ask)
                compared.append(other->report);
        }
        for (const HelpCause& cause : helpCauses(one->report, m_here.value(id), name, compared)) {
            QVariantList fixes;
            for (const HelpFix& fix : cause.fixes)
                fixes.append(QVariantMap{ { str("do"), fix.what }, { str("to"), fix.to }, { str("text"), words(fix) } });
            causes.append(QVariantMap{ { str("title"), cause.title }, { str("why"), cause.why }, { str("likely"), cause.sure == HelpCause::Sure::Likely }, { str("fixes"), fixes } });
        }
    }
    QVariantList fixes;
    for (int at = 0; at < one->fixes.size(); ++at) {
        const Done done = m_done.value(id + QLatin1Char('/') + QString::number(at));
        fixes.append(QVariantMap{ { str("index"), at }, { str("text"), words(one->fixes.at(at)) }, { str("state"), done.state }, { str("problem"), done.problem }, { str("back"), static_cast<bool>(done.back) } });
    }
    return { { str("id"), one->id },
             { str("mine"), one->mine },
             { str("ask"), one->ask },
             { str("compare"), one->compare },
             { str("about"), calledFor(*one) ? calledFor(*one)->id : QString() },
             { str("others"), others },
             { str("who"), QVariantMap{ { str("id"), one->other }, { str("name"), one->otherName }, { str("uuid"), dashedUuid(one->other) } } },
             { str("at"), one->at },
             { str("share"), one->share },
             { str("name"), one->name },
             { str("instanceId"), instanceFor(*one) },
             { str("lines"), lines },
             { str("partly"), !one->report.leftOut.isEmpty() },
             { str("causes"), causes },
             { str("answered"), one->answered },
             { str("fixes"), fixes } };
}

QVariantList HelpDesk::letters() const
{
    QVariantList out;
    for (const Letter& one : m_letters)
        out.append(letter(one.id));
    return out;
}

QVariantList HelpDesk::friendsFor(const QString& instanceId) const
{
    if (!Service::available())
        return {};
    // Whoever made the pack knows it best, then those who look after it.
    QString owner;
    QStringList crew;
    Sharing* packs = Sharing::forWindow(m_window);
    if (InstanceItem* item = m_library->itemFor(instanceId); item && packs) {
        if (const auto* pack = qobject_cast<SharedPack*>(packs->packFor(item))) {
            const QVariantMap known = m_crew->of(pack->packId());
            owner = known.value(str("owner")).toMap().value(str("id")).toString();
            for (const QVariant& person : known.value(str("people")).toList())
                crew.append(person.toMap().value(str("id")).toString());
        }
    }
    QVariantList out;
    for (const PortalAccount::Person& person : Service::get()->people().friends())
        out.append(QVariantMap{ { str("id"), person.id }, { str("name"), person.name }, { str("uuid"), dashedUuid(person.id) }, { str("owner"), !owner.isEmpty() && person.id == owner }, { str("crew"), crew.contains(person.id) } });
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        const QVariantMap one = a.toMap();
        const QVariantMap two = b.toMap();
        const auto rank = [](const QVariantMap& person) { return person.value(str("owner")).toBool() ? 0 : person.value(str("crew")).toBool() ? 1 : 2; };
        return rank(one) != rank(two) ? rank(one) < rank(two) : QString::localeAwareCompare(one.value(str("name")).toString(), two.value(str("name")).toString()) < 0;
    });
    return out;
}

// ---------------------------------------------------------------------------
// How it runs here

void HelpDesk::gather(const QString& instanceId, bool withPack, const std::function<void(const QString&, const HelpReport&)>& then)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    if (!instance)
        return then(tr("The instance is no longer in your library."), {});
    HelpReport report;
    const PortalAccount::Game game = PortalAccount::gameOf(instance);
    report.minecraft = game.minecraft;
    report.loader = game.loader.isEmpty() ? str("vanilla") : game.loader;
    report.loaderVersion = game.loader.isEmpty() ? QString() : game.loaderVersion;
    report.java = javaMajor(instance->settings()->get(str("JavaVersion")).toString());
    report.given = instance->settings()->get(str("MaxMemAlloc")).toInt();
    report.mods = std::max(0, item->modCount());
    const auto* pack = [&]() -> const SharedPack* {
        Sharing* packs = Sharing::forWindow(m_window);
        return packs ? qobject_cast<SharedPack*>(packs->packFor(item)) : nullptr;
    }();
    if (pack) {
        report.version = pack->version();
        report.newest = pack->updateAvailable() ? std::max(pack->version(), pack->update().toMap().value(str("version")).toInt()) : pack->version();
    }
    const bool shared = pack != nullptr;
    const QString root = instance->gameRoot();
    (void)QtConcurrent::run([report, instanceId, own = instance->instanceRoot(), running = item->running() || item->launching(), root, played = item->lastPlayed(), launches = RuntimeLaunch::dataDir(str("launches"))] { return measure(report, instanceId, own, running, root, played, launches); })
        .then(this, [this, instanceId, root, shared, withPack, then](const Measured& found) {
            HelpReport out = found.report;
            if (!withPack)
                return then({}, out);
            if (!shared) {
                // No pack to compare with. What a crash points at still gets its name.
                if (found.suspects.isEmpty())
                    return then({}, out);
                m_crew->scan(instanceId, [out, then, suspects = found.suspects](bool, const PackNow& now) mutable {
                    nameSuspects(suspects, now.files, &out);
                    then({}, out);
                });
                return;
            }
            m_crew->apart(instanceId, [out, root, then, suspects = found.suspects](const PackCrew::Apart& apart) mutable {
                // Modrinth did not answer: the rest is still worth sending, and nothing is claimed about the pack.
                if (!apart.problem.isEmpty())
                    return then({}, out);
                for (const PackChange& change : apart.what.changes) {
                    const QString project = str("m:") + change.project;
                    if (change.what == PackChange::Do::Add) {
                        out.more.append(project);
                    } else if (change.what == PackChange::Do::Set) {
                        out.apart.append(project);
                    } else if (change.what == PackChange::Do::Remove) {
                        const auto was = std::find_if(apart.before.files.cbegin(), apart.before.files.cend(), [&](const SnapshotFile& file) { return file.projectId == change.project; });
                        const bool off = was != apart.before.files.cend() && QFile::exists(root + QLatin1Char('/') + was->rel + str(".disabled"));
                        (off ? out.off : out.less).append(project);
                    }
                }
                out.others = static_cast<int>(apart.what.unlisted.size());
                nameSuspects(suspects, apart.now.files, &out);
                then({}, out);
            });
        });
}

void HelpDesk::prepare(const QString& instanceId)
{
    gather(instanceId, true, [this, instanceId](const QString& problem, const HelpReport& report) {
        QVariantList lines;
        if (problem.isEmpty()) {
            m_ready.insert(instanceId, report);
            for (const HelpLine& line : helpLines(report, [this](const QString& project) { return nameOf(project); }))
                lines.append(QVariantMap{ { str("group"), line.group }, { str("text"), line.text } });
        }
        emit prepared(instanceId, { { str("failed"), problem }, { str("lines"), lines } });
    });
}

void HelpDesk::look(const QString& id)
{
    const Letter* one = find(id);
    if (!one || one->mine || one->ask || m_here.contains(id))
        return;
    const QString instanceId = instanceFor(*one);
    if (instanceId.isEmpty())
        return;
    gather(instanceId, false, [this, id](const QString& problem, const HelpReport& report) {
        if (!problem.isEmpty())
            return;
        m_here.insert(id, report);
        ++m_revision;
        emit changed();
    });
}

// ---------------------------------------------------------------------------
// Between the two

void HelpDesk::call(const QByteArray& verb, const QString& path, const QJsonObject& body, const QString& what, const std::function<void()>& then)
{
    if (!Service::available() || !Service::get()->signedIn()) {
        emit told(what, tr("Sign in to Portal first."));
        return;
    }
    Service::get()->call(this, verb, path, body, [this, what, then](const Reply& reply) {
        if (!reply.ok) {
            emit told(what, !reply.message.isEmpty() ? reply.message : tr("Portal could not be reached. Try again in a moment."));
            return;
        }
        if (then)
            then();
        emit told(what, {});
        m_crew->refresh();
    });
}

void HelpDesk::compare(const QString& id, const QStringList& who)
{
    const Letter* one = find(id);
    if (!one || who.isEmpty() || one->share.isEmpty())
        return;
    if (!Service::available() || !Service::get()->signedIn()) {
        emit told(str("compare"), tr("Sign in to Portal first."));
        return;
    }
    // One word at the end for all of them; the first thing that went wrong is the one worth reading.
    const auto left = std::make_shared<qsizetype>(who.size());
    const auto problem = std::make_shared<QString>();
    for (const QString& person : who) {
        const QJsonObject body{ { str("id"), QUuid::createUuid().toString(QUuid::Id128) }, { str("to"), person }, { str("kind"), str("ask") }, { str("compare"), true }, { str("share"), one->share }, { str("name"), one->name } };
        Service::get()->call(this, "POST", str("/help"), body, [this, left, problem](const Reply& reply) {
            if (!reply.ok && problem->isEmpty())
                *problem = !reply.message.isEmpty() ? reply.message : tr("Portal could not be reached. Try again in a moment.");
            if (--*left > 0)
                return;
            emit told(str("compare"), *problem);
            m_crew->refresh();
        });
    }
}

void HelpDesk::send(const QString& instanceId, const QString& who, const QStringList& leftOut, const QString& asked)
{
    const Letter* question = find(asked);
    const bool compare = question && question->ask && question->compare;
    const InstanceItem* item = m_library->itemFor(instanceId);
    const auto ready = m_ready.constFind(instanceId);
    if (!item || ready == m_ready.cend())
        return;
    Sharing* packs = Sharing::forWindow(m_window);
    const auto* pack = packs ? qobject_cast<SharedPack*>(packs->packFor(const_cast<InstanceItem*>(item))) : nullptr;
    const QString id = QUuid::createUuid().toString(QUuid::Id128);
    m_library->store()->setValue(str("help.") + id, instanceId);
    // A pack others have goes by the name they know. A private instance is not named at all.
    call("POST", str("/help"),
         { { str("id"), id }, { str("to"), who }, { str("kind"), str("help") }, { str("compare"), compare }, { str("share"), pack ? pack->packId() : QString() }, { str("name"), pack ? pack->name() : QString() }, { str("report"), ready->without(leftOut).json() } },
         str("send"));
}

void HelpDesk::ask(const QString& who, const QString& share, const QString& name)
{
    call("POST", str("/help"), { { str("id"), QUuid::createUuid().toString(QUuid::Id128) }, { str("to"), who }, { str("kind"), str("ask") }, { str("share"), share }, { str("name"), name } }, str("ask"));
}

void HelpDesk::answer(const QString& id, const QVariantList& fixes)
{
    if (!isWord(id))
        return;
    QJsonArray list;
    for (const HelpFix& fix : HelpFix::read(QJsonArray::fromVariantList(fixes)))
        list.append(fix.json());
    call("PUT", str("/help/") + id, { { str("fixes"), list } }, str("answer"));
}

void HelpDesk::close(const QString& id)
{
    if (!isWord(id))
        return;
    // What others showed for this one alone goes with it.
    if (const Letter* one = find(id); one && !one->compare && !one->mine && !one->ask) {
        const QList<const Letter*> others = comparisons(*one);
        const bool wanted = std::any_of(m_letters.cbegin(), m_letters.cend(), [&](const Letter& other) { return other.id != id && !other.compare && !other.mine && !other.ask && other.share == one->share; });
        if (!wanted && Service::available() && Service::get()->signedIn()) {
            for (const Letter* other : others)
                Service::get()->call(this, "DELETE", str("/help/") + other->id, {}, [](const Reply&) {});
        }
    }
    call("DELETE", str("/help/") + id, {}, str("close"));
}

// ---------------------------------------------------------------------------
// Doing what the friend proposes, on this PC

void HelpDesk::mark(const QString& key, const QString& state, const QString& problem, const std::function<void()>& back)
{
    m_done.insert(key, { state, problem, back });
    ++m_revision;
    emit changed();
}

void HelpDesk::apply(const QString& id, int index)
{
    const Letter* one = find(id);
    if (!one || !one->mine || index < 0 || index >= one->fixes.size())
        return;
    const QString key = id + QLatin1Char('/') + QString::number(index);
    if (m_done.value(key).state == QLatin1String("working") || m_done.value(key).state == QLatin1String("done"))
        return;
    const HelpFix fix = one->fixes.at(index);
    InstanceItem* item = m_library->itemFor(instanceFor(*one));
    if (!item || !item->instance())
        return mark(key, str("failed"), tr("The instance is no longer in your library."));
    if (item->running() || item->launching())
        return mark(key, str("failed"), tr("Close the game first."));

    if (fix.what == QLatin1String("pack")) {
        Sharing* packs = Sharing::forWindow(m_window);
        const auto* pack = packs ? qobject_cast<SharedPack*>(packs->packFor(item)) : nullptr;
        if (!pack)
            return mark(key, str("failed"), tr("This is not a shared pack any more."));
        // A newer version is agreed to where it always is, with everything it changes in sight.
        if (pack->updateAvailable()) {
            emit packWanted(pack->packId());
            return;
        }
        if (!m_righting.isEmpty())
            return;
        m_righting = key;
        mark(key, str("working"));
        m_crew->putRight(item->instanceId());
        return;
    }
    if (fix.what == QLatin1String("render"))
        return setOption(key, item, str("renderDistance"), fix.to.toInt());
    if (fix.what == QLatin1String("simulation"))
        return setOption(key, item, str("simulationDistance"), fix.to.toInt());
    if (fix.what == QLatin1String("shader"))
        return setShaderOff(key, item);
    if (fix.what == QLatin1String("off"))
        return switchOff(key, item, fix.to.toString());

    // The rest are settings of the instance, set the way its own page does.
    const auto settingsOf = [this](const QString& instanceId, const std::function<void(InstanceSettings&)>& with) {
        if (InstanceItem* there = m_library->itemFor(instanceId); there && !there->running() && !there->launching()) {
            InstanceSettings settings;
            settings.setInstance(there);
            with(settings);
        }
    };
    const QString instanceId = item->instanceId();
    if (fix.what == QLatin1String("memory")) {
        settingsOf(instanceId, [&](InstanceSettings& settings) {
            const int was = settings.memoryMb();
            // A friend's number, held to what this PC can give.
            const int to = std::clamp(fix.to.toInt(), 1024, settings.memoryCeilingMb());
            settings.setMemoryMb(to);
            mark(key, str("done"), {}, [settingsOf, instanceId, was] { settingsOf(instanceId, [was](InstanceSettings& again) { again.setMemoryMb(was); }); });
        });
    } else if (fix.what == QLatin1String("chip")) {
        settingsOf(instanceId, [&](InstanceSettings& settings) {
            if (settings.useFastChip())
                mark(key, str("done"), {}, [settingsOf, instanceId] { settingsOf(instanceId, [](InstanceSettings& again) { again.leaveChip(); }); });
            else
                mark(key, str("failed"), tr("Portal asks for the faster chip already. The settings of Windows or of the graphics driver decide otherwise."));
        });
    } else if (fix.what == QLatin1String("java")) {
        settingsOf(instanceId, [&](InstanceSettings& settings) {
            if (settings.javaManaged())
                return mark(key, str("failed"), tr("Portal chooses the Java already. The page of the instance says what the crash needs."));
            const QString was = settings.javaPath();
            settings.setJavaManaged(true);
            mark(key, str("done"), {}, [settingsOf, instanceId, was] { settingsOf(instanceId, [was](InstanceSettings& again) { again.setJavaPath(was); }); });
        });
    }
}

void HelpDesk::undo(const QString& id, int index)
{
    const QString key = id + QLatin1Char('/') + QString::number(index);
    if (const std::function<void()> back = m_done.value(key).back) {
        const Letter* one = find(id);
        const InstanceItem* item = one ? m_library->itemFor(instanceFor(*one)) : nullptr;
        if (item && (item->running() || item->launching())) {
            m_done[key].problem = tr("Close the game first.");
        } else {
            m_done.remove(key);
            back();
        }
        ++m_revision;
        emit changed();
    }
}

void HelpDesk::setOption(const QString& key, InstanceItem* item, const QString& option, int value)
{
    const QString file = FS::PathCombine(item->instance()->gameRoot(), str("options.txt"));
    const QString backups = FS::PathCombine(item->instance()->instanceRoot(), str("backups/options"));
    mark(key, str("working"));
    (void)QtConcurrent::run([file, backups, option, value] { return GameOptions::write(file, { { option, QString::number(value) } }, backups); })
        .then(this, [this, key, file](const GameOptions::Saved& saved) {
            if (!saved.ok)
                return mark(key, str("failed"), saved.problem);
            mark(key, str("done"), {}, [file, saved] { (void)GameOptions::takeBack(file, saved); });
        });
}

void HelpDesk::setShaderOff(const QString& key, InstanceItem* item)
{
    // One word in the file of Iris or OptiFine; every other setting of the shader stays.
    const QString game = item->instance()->gameRoot();
    const bool iris = QFile::exists(game + str("/config/iris.properties"));
    const QString path = game + (iris ? str("/config/iris.properties") : str("/optionsshaders.txt"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
        return mark(key, str("failed"), tr("There is no shader to switch off here."));
    const QByteArray before = file.readAll();
    file.close();
    const QByteArray name = iris ? QByteArray("enableShaders") : QByteArray("shaderPack");
    const QByteArray off = iris ? QByteArray("enableShaders=false") : QByteArray("shaderPack=OFF");
    QList<QByteArray> lines = before.split('\n');
    bool found = false;
    for (QByteArray& line : lines) {
        if (!line.startsWith(name + '='))
            continue;
        line = off + (line.endsWith('\r') ? QByteArray("\r") : QByteArray());
        found = true;
    }
    if (!found)
        lines.prepend(off);
    const auto write = [path](const QByteArray& bytes) {
        QSaveFile target(path);
        return target.open(QIODevice::WriteOnly) && target.write(bytes) == bytes.size() && target.commit();
    };
    const QByteArray after = lines.join('\n');
    if (!write(after))
        return mark(key, str("failed"), tr("The shader's settings could not be written."));
    mark(key, str("done"), {}, [path, before, after, write] {
        // Only while nobody has changed it since.
        QFile now(path);
        if (now.open(QIODevice::ReadOnly) && now.readAll() == after) {
            now.close();
            (void)write(before);
        }
    });
}

void HelpDesk::switchOff(const QString& key, InstanceItem* item, const QString& project)
{
    mark(key, str("working"));
    const QString instanceId = item->instanceId();
    m_crew->scan(instanceId, [this, key, instanceId, wanted = project.section(QLatin1Char(':'), 1)](bool ok, const PackNow& now) {
        const InstanceItem* there = m_library->itemFor(instanceId);
        const auto file = std::find_if(now.files.cbegin(), now.files.cend(), [&](const SnapshotFile& one) { return one.projectId == wanted; });
        if (!ok || !there || !there->instance() || file == now.files.cend())
            return mark(key, str("failed"), ok ? tr("It is not here any more.") : tr("Modrinth could not be reached, so nothing was changed."));
        if (there->running() || there->launching())
            return mark(key, str("failed"), tr("Close the game first."));
        const QString on = there->instance()->gameRoot() + QLatin1Char('/') + file->rel;
        const QString off = on + str(".disabled");
        if (QFile::exists(off) || !QFile::rename(on, off))
            return mark(key, str("failed"), tr("The file could not be switched off."));
        mark(key, str("done"), {}, [on, off] {
            if (!QFile::exists(on))
                (void)QFile::rename(off, on);
        });
    });
}

void HelpDesk::lab(const QVariantMap& command)
{
#ifdef LAUNCHER_UI_DRIVER
    m_lab = true;
    if (command.contains(str("letters")))
        read(QJsonArray::fromVariantList(command.value(str("letters")).toList()));
    if (command.contains(str("here")))
        m_here.insert(command.value(str("letter")).toString(), HelpReport::read(QJsonObject::fromVariantMap(command.value(str("here")).toMap())));
    if (command.contains(str("report"))) {
        const QString instanceId = command.value(str("instanceId")).toString();
        const HelpReport report = HelpReport::read(QJsonObject::fromVariantMap(command.value(str("report")).toMap()));
        m_ready.insert(instanceId, report);
        QVariantList lines;
        for (const HelpLine& line : helpLines(report, [this](const QString& project) { return nameOf(project); }))
            lines.append(QVariantMap{ { str("group"), line.group }, { str("text"), line.text } });
        emit prepared(instanceId, { { str("failed"), QString() }, { str("lines"), lines } });
    }
    ++m_revision;
    emit changed();
#else
    Q_UNUSED(command)
#endif
}

}  // namespace Portal
