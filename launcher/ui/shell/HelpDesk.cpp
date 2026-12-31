// SPDX-License-Identifier: GPL-3.0-only
#include "HelpDesk.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <memory>
#include <utility>

#include "CrashWatch.h"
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
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/runtime/GpuAdapters.h"
#include "minecraft/runtime/LaunchStore.h"
#include "minecraft/runtime/ModCheck.h"
#include "onboarding/Hardware.h"
#include "portalaccount/Account.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "portalsocial/PackState.h"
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

// The line that names the pack. The rest of the groups are HelpReport's.
const QString kName = QStringLiteral("name");

const QString kIris = QStringLiteral("config/iris.properties");
const QString kOptifine = QStringLiteral("optionsshaders.txt");

// What the game calls it in options.txt.
QString optionOf(const HelpFix& fix)
{
    return fix.what == QLatin1String("render") ? QStringLiteral("renderDistance") : QStringLiteral("simulationDistance");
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

// A friend's number, held to what this PC can give.
int memoryFor(const HelpFix& fix, int most)
{
    return std::clamp(fix.to.toInt(), 1024, most);
}

QString gigabytes(int mb)
{
    const double gb = mb / 1024.0;
    return HelpDesk::tr("%1 GB").arg(QLocale().toString(gb, 'f', std::abs(gb - qRound(gb)) < 0.05 ? 0 : 1));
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
    // The files of the mods the crash report named.
    QStringList suspects;
};
Measured measure(HelpReport report, const QString& instanceId, const QString& root, bool running, const QString& game, const QString& mods, double played, const QString& launches)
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
        QStringList named = crash.value(str("culprits")).toStringList();
        if (const QString file = crash.value(str("culpritFile")).toString(); !file.isEmpty())
            named.prepend(file);
        if (!named.isEmpty())
            out.suspects = suspectFiles(named, ::Runtime::readModFolder(mods));
    }
    out.report = report;
    return out;
}

void nameSuspects(const QStringList& suspects, const QList<SnapshotFile>& files, HelpReport* report)
{
    for (const QString& suspect : suspects) {
        const auto file = std::find_if(files.cbegin(), files.cend(), [&](const SnapshotFile& one) { return one.rel.section(QLatin1Char('/'), -1).compare(suspect, Qt::CaseInsensitive) == 0; });
        if (file == files.cend())
            continue;
        if (file->projectId.isEmpty()) {
            report->otherSuspects++;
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
    // The names of mods come from there, and whether the service has any of this.
    m_offered = available();
    connect(crew, &PackCrew::changed, this, [this] {
        const bool offered = available();
        if (offered == m_offered && m_letters.isEmpty())
            return;
        m_offered = offered;
        if (!offered)
            m_letters.clear();
        ++m_revision;
        emit changed();
    });
    connect(crew, &PackCrew::told, this, [this](const QString&, const QString& what, const QString& problem) {
        if (what != QLatin1String("right") || m_righting.key.isEmpty())
            return;
        const Righting done = std::exchange(m_righting, {});
        // Whatever got as far as changing files keeps its way back.
        if (done.undo ? problem.isEmpty() : !problem.isEmpty() && !m_crew->touched())
            unnote(done.instanceId, done.key);
        mark(done.key, !problem.isEmpty() ? str("failed") : done.undo ? QString() : str("done"), problem);
    });
    if (NoticeCentre* centre = NoticeCentre::get()) {
        connect(centre, &NoticeCentre::acted, this, [this](const QString& action, const QString&) {
            static const QString show = QStringLiteral("help.show:");
            if (action.startsWith(show) && available() && (!Window::active() || Window::active() == m_window))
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
            m_seen.clear();
            ++m_revision;
            emit changed();
        });
        connect(Service::get(), &Service::peopleChanged, this, &HelpDesk::notePlaying);
        notePlaying();
    }
}

bool HelpDesk::available() const
{
    return m_lab || (Service::available() && Service::get()->signedIn() && Service::get()->looksAfterPacks());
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
        notice.detail = tr("This helps them find out why it runs badly for someone else. You choose what they see.");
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
    } else if (!one.ask && !one.mine && one.answered <= 0 && one.report.isCrashOnly()) {
        // Told, not asked: worth knowing for whoever made the pack, and several of them are one row.
        notice.stamp = str("crashed");
        notice.act = Notices::Act::See;
        notice.title = tr("%1 crashed for %2 on version %3").arg(pack, one.otherName).arg(one.report.version);
        notice.detail = one.report.suspects.size() == 1 ? tr("The report points at %1.").arg(nameOf(one.report.suspects.first())) : tr("The report names no single mod.");
        notice.fold = str("packcrash.") + one.share;
        notice.folded = tr("%1 friends told you that %2 crashes").arg(QStringLiteral("%1"), pack);
    } else if (!one.ask && !one.mine && one.answered <= 0) {
        notice.stamp = str("help");
        notice.title = tr("%1 asks you for help with %2").arg(one.otherName, pack);
        notice.detail = tr("Portal compares it with yours and names the likely cause.");
    } else if (!one.ask && one.mine && one.answered > 0) {
        notice.stamp = QString::number(one.answered, 'f', 0);
        notice.act = one.fixes.isEmpty() ? Notices::Act::See : Notices::Act::Fix;
        notice.title = one.fixes.isEmpty() ? tr("%1 looked at %2").arg(one.otherName, pack) : tr("%1 may have found the problem with %2").arg(one.otherName, pack);
        notice.detail = one.fixes.isEmpty() ? tr("They didn't find a fix Portal can apply.") : tr("You choose what to change.");
    } else {
        NoticeCentre::settle(key);
        return;
    }
    NoticeCentre::tell(notice);
}

QString HelpDesk::words(const HelpFix& fix) const
{
    if (fix.what == QLatin1String("pack"))
        return tr("Reset the pack to the shared version");
    if (fix.what == QLatin1String("chip"))
        return tr("Run the game on the faster graphics chip");
    if (fix.what == QLatin1String("java"))
        return tr("Let Portal choose the Java version");
    if (fix.what == QLatin1String("memory"))
        return tr("Give the game %1 of memory").arg(gigabytes(fix.to.toInt()));
    if (fix.what == QLatin1String("render"))
        return tr("Set render distance to %1 chunks").arg(fix.to.toInt());
    if (fix.what == QLatin1String("simulation"))
        return tr("Set simulation distance to %1 chunks").arg(fix.to.toInt());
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
    // What the press would do on this PC, not what the friend wrote down.
    const auto fitting = [](HelpFix fix) {
        if (fix.what == QLatin1String("memory"))
            fix.to = memoryFor(fix, InstanceSettings().memoryCeilingMb());
        return fix;
    };
    QVariantList fixes;
    const QString here = one->mine ? instanceFor(*one) : QString();
    for (int at = 0; at < one->fixes.size(); ++at) {
        const QString key = id + QLatin1Char('/') + QString::number(at);
        const Done done = m_done.value(key);
        // What was done stays done after the launcher was closed.
        const bool back = !here.isEmpty() && notes(here).find(key);
        fixes.append(QVariantMap{ { str("key"), key }, { str("index"), at }, { str("text"), words(fitting(one->fixes.at(at))) }, { str("state"), back && done.state != QLatin1String("working") ? str("done") : done.state }, { str("problem"), done.problem }, { str("back"), back } });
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
    // Whoever made the pack knows it best, then a friend it runs for, then those who look after it.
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
    const QString playing = playsToo(instanceId).value(str("id")).toString();
    for (const PortalAccount::Person& person : Service::get()->people().friends())
        out.append(QVariantMap{ { str("plays"), !playing.isEmpty() && person.id == playing }, { str("id"), person.id }, { str("name"), person.name }, { str("uuid"), dashedUuid(person.id) }, { str("owner"), !owner.isEmpty() && person.id == owner }, { str("crew"), crew.contains(person.id) } });
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        const QVariantMap one = a.toMap();
        const QVariantMap two = b.toMap();
        const auto rank = [](const QVariantMap& person) { return person.value(str("owner")).toBool() ? 0 : person.value(str("plays")).toBool() ? 1 : person.value(str("crew")).toBool() ? 2 : 3; };
        return rank(one) != rank(two) ? rank(one) < rank(two) : QString::localeAwareCompare(one.value(str("name")).toString(), two.value(str("name")).toString()) < 0;
    });
    return out;
}

void HelpDesk::notePlaying()
{
    bool news = false;
    for (const PortalAccount::Person& person : Service::get()->people().friends()) {
        if (person.state != PortalAccount::Person::State::Playing || (person.game.pack.isEmpty() && person.game.mark.isEmpty()) || m_seen.value(person.id) == person.game)
            continue;
        m_seen.insert(person.id, person.game);
        news = true;
    }
    if (news) {
        ++m_revision;
        emit changed();
    }
}

QVariantMap HelpDesk::playsToo(const QString& instanceId) const
{
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!available() || !Service::available() || !item || !item->instance())
        return {};
    const QString here = PortalAccount::gameOf(item->instance()).pack;
    QString share;
    if (Sharing* packs = Sharing::forWindow(m_window)) {
        if (const auto* pack = qobject_cast<SharedPack*>(packs->packFor(item)))
            share = pack->packId();
    }
    QVariantMap out;
    for (const PortalAccount::Person& person : Service::get()->people().friends()) {
        const PortalAccount::Game there = m_seen.value(person.id);
        // "modrinth:<project>:<version>": the same project will do, the same version says more.
        const bool same = !here.isEmpty() && there.pack == here;
        const bool pack = same || (!here.isEmpty() && !there.pack.isEmpty() && there.pack.section(QLatin1Char(':'), 0, 1) == here.section(QLatin1Char(':'), 0, 1));
        const bool shared = !share.isEmpty() && !there.mark.isEmpty() && there.mark == PortalSocial::sharedMark(share, person.id);
        if (!pack && !shared)
            continue;
        if (out.isEmpty() || same)
            out = { { str("id"), person.id }, { str("name"), person.name }, { str("same"), same } };
        if (same)
            break;
    }
    return out;
}

QString HelpDesk::crashNow(const QString& instanceId) const
{
    const CrashBook::Entry* crash = CrashBook::newest(CrashWatch::get()->book(instanceId));
    Sharing* packs = Sharing::forWindow(m_window);
    InstanceItem* item = m_library->itemFor(instanceId);
    const auto* pack = packs && item ? qobject_cast<SharedPack*>(packs->packFor(item)) : nullptr;
    return crash && !crash->solved && pack && pack->version() >= 0 ? QString::number(pack->version()) + QLatin1Char('|') + crash->signature : QString();
}

QVariantMap HelpDesk::owner(const QString& instanceId) const
{
    const QString crash = available() ? crashNow(instanceId) : QString();
    if (crash.isEmpty())
        return {};
    for (const QVariant& one : friendsFor(instanceId)) {
        const QVariantMap person = one.toMap();
        if (person.value(str("owner")).toBool())
            return { { str("id"), person.value(str("id")) }, { str("name"), person.value(str("name")) }, { str("told"), m_library->store()->value(str("crashTold.") + instanceId).toString() == crash } };
    }
    return {};
}

void HelpDesk::prepareCrash(const QString& instanceId)
{
    gather(instanceId, [this, instanceId](const QString& problem, const HelpReport& report) {
        const HelpReport crash = report.crashOnly();
        if (problem.isEmpty() && crash.isCrashOnly())
            show(instanceId, crash);
        else
            emit prepared(instanceId, { { str("failed"), problem.isEmpty() ? tr("The files of that crash are gone, so there is nothing to tell.") : problem }, { str("lines"), QVariantList() } });
    });
}

void HelpDesk::tellOwner(const QString& instanceId)
{
    const QVariantMap person = owner(instanceId);
    const auto ready = m_ready.constFind(instanceId);
    if (person.isEmpty() || ready == m_ready.cend() || !ready->report.isCrashOnly() || ready->share.isEmpty())
        return;
    const QString id = QUuid::createUuid().toString(QUuid::Id128);
    const QString crash = crashNow(instanceId);
    m_library->store()->setValue(str("help.") + id, instanceId);
    call("POST", str("/help"),
         { { str("id"), id }, { str("to"), person.value(str("id")).toString() }, { str("kind"), str("help") }, { str("compare"), false }, { str("share"), ready->share }, { str("name"), ready->name }, { str("report"), ready->report.json() } },
         str("tell"), [this, instanceId, crash] {
             m_library->store()->setValue(str("crashTold.") + instanceId, crash);
             ++m_revision;
             emit changed();
         });
}

QVariantList HelpDesk::crashesOf(const QString& instanceId) const
{
    struct Told {
        int version = -1;
        QString mod;
        QStringList who;
        QStringList names;
        QString letter;
    };
    QList<Told> all;
    for (const Letter& one : m_letters) {
        if (one.mine || one.ask || one.compare || one.answered > 0 || !one.report.isCrashOnly() || instanceFor(one) != instanceId)
            continue;
        const QString mod = one.report.suspects.size() == 1 && one.report.otherSuspects == 0 ? nameOf(one.report.suspects.first()) : QString();
        auto same = std::find_if(all.begin(), all.end(), [&](const Told& told) { return told.version == one.report.version && told.mod == mod; });
        if (same == all.end()) {
            all.append(Told{ one.report.version, mod, {}, {}, one.id });
            same = std::prev(all.end());
        }
        if (!same->who.contains(one.other)) {
            same->who.append(one.other);
            same->names.append(one.otherName);
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const Told& a, const Told& b) { return a.version > b.version; });
    QVariantList out;
    for (const Told& told : std::as_const(all))
        out.append(QVariantMap{ { str("version"), told.version }, { str("mod"), told.mod }, { str("names"), told.names }, { str("letter"), told.letter } });
    return out;
}

// ---------------------------------------------------------------------------
// How it runs here

void HelpDesk::gather(const QString& instanceId, const std::function<void(const QString&, const HelpReport&)>& then)
{
    InstanceItem* item = m_library->itemFor(instanceId);
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    if (!instance)
        return then(tr("The instance is no longer in your library."), {});
    HelpReport report;
    // Read from its file the first time somebody asks; unread, it would say Minecraft without a loader.
    if (!instance->loadedPackProfile())
        return then(tr("Portal could not read this instance's Minecraft version and loader."), {});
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
    (void)QtConcurrent::run([report, instanceId, own = instance->instanceRoot(), mods = instance->modsRoot(), running = item->running() || item->launching(), root, played = item->lastPlayed(), launches = RuntimeLaunch::dataDir(str("launches"))] { return measure(report, instanceId, own, running, root, mods, played, launches); })
        .then(this, [this, instanceId, root, shared, then](const Measured& found) {
            HelpReport out = found.report;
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
                out.compared = true;
                out.others = static_cast<int>(apart.what.unlisted.size());
                nameSuspects(suspects, apart.now.files, &out);
                then({}, out);
            });
        });
}

void HelpDesk::prepare(const QString& instanceId)
{
    gather(instanceId, [this, instanceId](const QString& problem, const HelpReport& report) {
        if (problem.isEmpty())
            show(instanceId, report);
        else
            emit prepared(instanceId, { { str("failed"), problem }, { str("lines"), QVariantList() } });
    });
}

void HelpDesk::show(const QString& instanceId, const HelpReport& report)
{
    Ready ready;
    // Read back from what would go, so that the lines are about that and nothing else.
    ready.report = HelpReport::read(report.json());
    Sharing* packs = Sharing::forWindow(m_window);
    InstanceItem* item = m_library->itemFor(instanceId);
    if (const auto* pack = packs && item ? qobject_cast<SharedPack*>(packs->packFor(item)) : nullptr) {
        ready.share = pack->packId();
        ready.name = pack->sharedName();
    }
    QVariantList lines;
    // A pack others have goes by the name they know. An instance of one's own is not named at all.
    if (!ready.share.isEmpty())
        lines.append(QVariantMap{ { str("group"), kName }, { str("text"), tr("It is about the pack %1.").arg(ready.name) } });
    for (const HelpLine& line : helpLines(ready.report, [this](const QString& project) { return nameOf(project); }))
        lines.append(QVariantMap{ { str("group"), line.group }, { str("text"), line.text } });
    m_ready.insert(instanceId, ready);
    emit prepared(instanceId, { { str("failed"), QString() }, { str("lines"), lines } });
}

void HelpDesk::look(const QString& id)
{
    const Letter* one = find(id);
    if (!one || one->mine || one->ask || m_here.contains(id))
        return;
    const QString instanceId = instanceFor(*one);
    if (instanceId.isEmpty())
        return;
    gather(instanceId, [this, id](const QString& problem, const HelpReport& report) {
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
    if (!available()) {
        emit told(what, tr("Portal could not be reached. Try again in a moment."));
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
    const auto ready = m_ready.constFind(instanceId);
    if (!m_library->itemFor(instanceId) || ready == m_ready.cend())
        return;
    const bool named = !leftOut.contains(kName);
    const QString id = QUuid::createUuid().toString(QUuid::Id128);
    m_library->store()->setValue(str("help.") + id, instanceId);
    call("POST", str("/help"),
         { { str("id"), id }, { str("to"), who }, { str("kind"), str("help") }, { str("compare"), compare }, { str("share"), named ? ready->share : QString() }, { str("name"), named ? ready->name : QString() }, { str("report"), ready->report.without(leftOut).json() } },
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

void HelpDesk::mark(const QString& key, const QString& state, const QString& problem)
{
    if (state.isEmpty() && problem.isEmpty())
        m_done.remove(key);
    else
        m_done.insert(key, { state, problem });
    ++m_revision;
    emit changed();
}

HelpNotes& HelpDesk::notes(const QString& instanceId) const
{
    auto there = m_notes.find(instanceId);
    if (there == m_notes.end()) {
        const InstanceItem* item = m_library->itemFor(instanceId);
        // One that is gone, or not read yet, is asked again the next time.
        static HelpNotes none{ QString() };
        if (!item || !item->instance())
            return none = HelpNotes{ QString() };
        there = m_notes.insert(instanceId, HelpNotes(item->instance()->instanceRoot()));
    }
    return *there;
}

bool HelpDesk::note(const QString& instanceId, const HelpChange& change, const QJsonObject& was)
{
    HelpChange next = change;
    next.was = was;
    next.at = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    // Read anew: another window of Portal may have written there.
    m_notes.remove(instanceId);
    return notes(instanceId).add(next);
}

void HelpDesk::unnote(const QString& instanceId, const QString& key)
{
    m_notes.remove(instanceId);
    (void)notes(instanceId).take(key);
}

QVariantList HelpDesk::changesIn(const QString& instanceId) const
{
    QVariantList out;
    for (HelpChange one : notes(instanceId).all()) {
        if (one.fix.what == QLatin1String("memory"))
            one.fix.to = one.was.value(str("to")).toInt();
        const Done done = m_done.value(one.key);
        out.prepend(QVariantMap{ { str("key"), one.key }, { str("by"), one.by }, { str("at"), one.at }, { str("text"), words(one.fix) }, { str("state"), done.state.isEmpty() || done.state == QLatin1String("failed") ? str("done") : done.state }, { str("problem"), done.problem }, { str("back"), true } });
    }
    return out;
}

void HelpDesk::keep(const QString& instanceId)
{
    const QList<HelpChange> all = notes(instanceId).all();
    for (const HelpChange& one : all) {
        if (m_done.value(one.key).state == QLatin1String("working"))
            continue;
        unnote(instanceId, one.key);
        m_done.insert(one.key, { str("done"), {} });
    }
    ++m_revision;
    emit changed();
}

void HelpDesk::apply(const QString& id, int index)
{
    const Letter* one = find(id);
    if (!one || !one->mine || index < 0 || index >= one->fixes.size())
        return;
    HelpChange change;
    change.key = id + QLatin1Char('/') + QString::number(index);
    change.by = one->otherName;
    change.fix = one->fixes.at(index);
    const QString key = change.key;
    const HelpFix fix = change.fix;
    const QString instanceId = instanceFor(*one);
    if (m_done.value(key).state == QLatin1String("working") || m_done.value(key).state == QLatin1String("done") || notes(instanceId).find(key))
        return;
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item || !item->instance())
        return mark(key, str("failed"), tr("The instance is no longer in your library."));
    if (item->running() || item->launching())
        return mark(key, str("failed"), tr("Close the game first."));
    const QString unwritten = tr("Nothing was changed, because Portal could not save how to undo it.");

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
        if (!m_righting.key.isEmpty())
            return;
        m_righting = { key, instanceId, false };
        mark(key, str("working"));
        m_crew->putRight(instanceId, [this, instanceId, change](const QJsonObject& was) { return note(instanceId, change, was); });
        return;
    }
    const QString game = item->instance()->gameRoot();
    using Syntax = Sync::OptionsDocument::Syntax;
    if (fix.what == QLatin1String("render") || fix.what == QLatin1String("simulation"))
        return swap(instanceId, change, game + str("/options.txt"), Syntax::ColonLines, optionOf(fix), QString::number(fix.to.toInt()));
    if (fix.what == QLatin1String("shader")) {
        // One word in the file of Iris or OptiFine; every other setting of the shader stays.
        const bool iris = QFile::exists(game + str("/config/iris.properties"));
        if (!iris && !QFile::exists(game + str("/optionsshaders.txt")))
            return mark(key, str("failed"), tr("There is no shader to switch off here."));
        return swap(instanceId, change, game + QLatin1Char('/') + (iris ? kIris : kOptifine), Syntax::Properties, iris ? str("enableShaders") : str("shaderPack"), iris ? str("false") : str("OFF"));
    }
    if (fix.what == QLatin1String("off"))
        return switchOff(instanceId, change);

    // The rest are settings of the instance, set the way its own page does.
    InstanceSettings settings;
    settings.setInstance(item);
    if (fix.what == QLatin1String("memory")) {
        const int was = settings.memoryMb();
        const int to = memoryFor(fix, settings.memoryCeilingMb());
        if (to == was)
            return mark(key, str("already"), tr("The game can already use that much memory."));
        if (!note(instanceId, change, { { str("mb"), was }, { str("own"), item->instance()->settings()->get(str("OverrideMemory")).toBool() }, { str("to"), to } }))
            return mark(key, str("failed"), unwritten);
        settings.setMemoryMb(to);
        mark(key, str("done"));
    } else if (fix.what == QLatin1String("chip")) {
        if (!note(instanceId, change, {}))
            return mark(key, str("failed"), unwritten);
        if (settings.useFastChip())
            return mark(key, str("done"));
        unnote(instanceId, key);
        mark(key, str("already"), tr("Portal already asks for the faster chip. Your Windows or graphics driver settings override it."));
    } else if (fix.what == QLatin1String("java")) {
        if (settings.javaManaged())
            return mark(key, str("already"), tr("Portal already chooses the Java version. See the instance's page for help with the crash."));
        if (!note(instanceId, change, { { str("path"), settings.javaPath() } }))
            return mark(key, str("failed"), unwritten);
        settings.setJavaManaged(true);
        mark(key, str("done"));
    }
}

void HelpDesk::undo(const QString& instanceId, const QString& key)
{
    const HelpChange* there = notes(instanceId).find(key);
    if (!there || m_done.value(key).state == QLatin1String("working"))
        return;
    const HelpChange change = *there;
    const QString what = change.fix.what;
    // What it says stays with the change, which is still there to be undone.
    const auto failed = [this, key](const QString& why) { mark(key, str("done"), why); };
    InstanceItem* item = m_library->itemFor(instanceId);
    if (!item || !item->instance())
        return;
    if (item->running() || item->launching())
        return failed(tr("Close the game first."));
    const QString changed = tr("It was changed again since then, so it can't be undone.");
    const auto done = [this, instanceId, key] {
        unnote(instanceId, key);
        mark(key, {});
    };
    if (what == QLatin1String("pack")) {
        if (!m_righting.key.isEmpty())
            return;
        m_righting = { key, instanceId, true };
        mark(key, str("working"));
        m_crew->undoRight(instanceId, change.was);
        return;
    }
    const QString game = item->instance()->gameRoot() + QLatin1Char('/');
    using Syntax = Sync::OptionsDocument::Syntax;
    if (what == QLatin1String("render") || what == QLatin1String("simulation"))
        return swapBack(instanceId, key, game + str("options.txt"), Syntax::ColonLines, optionOf(change.fix), QString::number(change.fix.to.toInt()), change.was.value(str("value")).toString());
    if (what == QLatin1String("shader")) {
        const QString file = change.was.value(str("file")).toString();
        const bool iris = file == kIris;
        return swapBack(instanceId, key, game + file, Syntax::Properties, iris ? str("enableShaders") : str("shaderPack"), iris ? str("false") : str("OFF"), change.was.value(str("value")).toString());
    }
    if (what == QLatin1String("off")) {
        const QString on = game + change.was.value(str("rel")).toString();
        // On again, or replaced by another one, or gone: there is nothing left of the change.
        if (QFile::exists(on) || !QFile::exists(on + str(".disabled")))
            return failed(changed);
        if (!QFile::rename(on + str(".disabled"), on))
            return failed(tr("The file could not be switched on. Another program may have it open."));
        return done();
    }
    InstanceSettings settings;
    settings.setInstance(item);
    if (what == QLatin1String("memory")) {
        if (settings.memoryMb() != change.was.value(str("to")).toInt())
            return failed(changed);
        if (change.was.value(str("own")).toBool())
            settings.setMemoryMb(change.was.value(str("mb")).toInt());
        else
            settings.resetOwn({ str("memoryMb") });
    } else if (what == QLatin1String("chip")) {
        settings.leaveChip();
    } else if (what == QLatin1String("java")) {
        if (!settings.javaManaged())
            return failed(changed);
        settings.setJavaPath(change.was.value(str("path")).toString());
    }
    done();
}

void HelpDesk::swap(const QString& instanceId, const HelpChange& change, const QString& file, Sync::OptionsDocument::Syntax syntax, const QString& option, const QString& to)
{
    const QString key = change.key;
    QFile now(file);
    if (!now.open(QIODevice::ReadOnly) || now.size() > 4 * 1024 * 1024)
        return mark(key, str("failed"), tr("%1 could not be read. The game writes it when it is first played.").arg(file.section(QLatin1Char('/'), -1)));
    const auto document = Sync::OptionsDocument::parse(now.readAll(), syntax);
    now.close();
    if (syntax == Sync::OptionsDocument::Syntax::ColonLines && !document.contains(option))
        return mark(key, str("failed"), tr("This Minecraft version doesn't have that setting."));
    // Without a line of its own a shader is on.
    const QString was = document.contains(option) ? document.value(option) : str("true");
    if (was == to)
        return mark(key, str("already"), tr("It's already set that way."));
    QJsonObject before{ { str("value"), was } };
    if (syntax == Sync::OptionsDocument::Syntax::Properties)
        before.insert(str("file"), file.endsWith(kIris) ? kIris : kOptifine);
    if (!note(instanceId, change, before))
        return mark(key, str("failed"), tr("Nothing was changed, because Portal could not save how to undo it."));
    mark(key, str("working"));
    (void)QtConcurrent::run([file, syntax, option, to] { return swapValue(file, syntax, option, to); }).then(this, [this, instanceId, key](const Swapped& done) {
        if (!done.problem.isEmpty())
            unnote(instanceId, key);
        mark(key, done.problem.isEmpty() ? str("done") : str("failed"), done.problem);
    });
}

void HelpDesk::swapBack(const QString& instanceId, const QString& key, const QString& file, Sync::OptionsDocument::Syntax syntax, const QString& option, const QString& from, const QString& to)
{
    mark(key, str("working"));
    // The game writes the whole file anew each time it closes, so only this one value is looked at.
    (void)QtConcurrent::run([file, syntax, option, from, to] { return swapValue(file, syntax, option, to, from); }).then(this, [this, instanceId, key](const Swapped& done) {
        if (!done.problem.isEmpty())
            return mark(key, str("done"), done.problem);
        unnote(instanceId, key);
        mark(key, {});
    });
}

void HelpDesk::switchOff(const QString& instanceId, const HelpChange& change)
{
    const QString key = change.key;
    mark(key, str("working"));
    m_crew->scan(instanceId, [this, change, key, instanceId, wanted = change.fix.to.toString().section(QLatin1Char(':'), 1)](bool ok, const PackNow& now) {
        const InstanceItem* there = m_library->itemFor(instanceId);
        const auto file = std::find_if(now.files.cbegin(), now.files.cend(), [&](const SnapshotFile& one) { return one.projectId == wanted; });
        if (!ok || !there || !there->instance() || file == now.files.cend())
            return mark(key, str("failed"), ok ? tr("It isn't in this instance any more.") : tr("Modrinth could not be reached, so nothing was changed."));
        if (there->running() || there->launching())
            return mark(key, str("failed"), tr("Close the game first."));
        const QString on = there->instance()->gameRoot() + QLatin1Char('/') + file->rel;
        if (!note(instanceId, change, { { str("rel"), file->rel } }))
            return mark(key, str("failed"), tr("Nothing was changed, because Portal could not save how to undo it."));
        if (QFile::exists(on + str(".disabled")) || !QFile::rename(on, on + str(".disabled"))) {
            unnote(instanceId, key);
            return mark(key, str("failed"), tr("The file could not be switched off."));
        }
        mark(key, str("done"));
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
        show(instanceId, HelpReport::read(QJsonObject::fromVariantMap(command.value(str("report")).toMap())));
    }
    ++m_revision;
    emit changed();
#else
    Q_UNUSED(command)
#endif
}

}  // namespace Portal
