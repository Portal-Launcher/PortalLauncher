// SPDX-License-Identifier: GPL-3.0-only
#include "KeptWorld.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include <algorithm>

#include "KeptFile.h"
#include "SafeNames.h"
#include "store/StoreFiles.h"
#include "worldspace/Nbt.h"
#include "worldspace/WorldFiles.h"

namespace WorldKeep {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("WorldKeep", text);
}

QJsonArray marks(const QList<QByteArray>& list)
{
    QJsonArray out;
    for (const QByteArray& mark : list)
        out.append(QString::fromLatin1(mark.toHex()));
    return out;
}

QList<QByteArray> marks(const QJsonValue& value)
{
    QList<QByteArray> out;
    for (const QJsonValue& one : value.toArray()) {
        const QByteArray mark = QByteArray::fromHex(one.toString().toLatin1());
        if (mark.size() == kMark)
            out.append(mark);
    }
    return out;
}

// The names, sizes and dates of everything in a folder. What Minecraft only locks says nothing.
QByteArray looksLike(const QString& folder)
{
    QStringList lines;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        const QString name = QDir(folder).relativeFilePath(info.filePath());
        if (name != QLatin1String("session.lock"))
            lines.append(QStringLiteral("%1|%2|%3").arg(name).arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch()));
    }
    lines.sort();
    return QCryptographicHash::hash(lines.join(QLatin1Char('\n')).toUtf8(), QCryptographicHash::Sha256);
}

// One step for the file system, or none: never a copy, which could end half way.
bool moveFolder(const QString& from, const QString& to)
{
    if (QFileInfo::exists(to))
        return false;
    for (int attempt = 0; attempt < 5; attempt++) {
        if (attempt > 0)
            QThread::msleep(100 * attempt);
        if (QDir().rename(from, to))
            return true;
    }
    return false;
}

}  // namespace

KeptWorld::KeptWorld(QString note, QString home, QString worlds) : m_note(std::move(note)), m_home(std::move(home)), m_worlds(std::move(worlds))
{
    read();
}

void KeptWorld::read()
{
    KeptFile::State state = KeptFile::State::NotRead;
    const auto bytes = KeptFile::bytesOf(m_note, &state);
    if (state == KeptFile::State::Missing)
        return;
    const QJsonObject json = bytes ? QJsonDocument::fromJson(*bytes).object() : QJsonObject();
    if (json.value(QStringLiteral("format")).toInt() != 1) {
        m_readable = false;
        return;
    }
    m_folder = json.value(QStringLiteral("folder")).toString();
    if (!m_folder.isEmpty() && !SafeNames::isPlain(m_folder)) {
        m_folder.clear();
        m_readable = false;
        return;
    }
    for (const auto& one : json.value(QStringLiteral("folders")).toArray())
        called(one.toString());
    called(m_folder);
    m_same = QByteArray::fromHex(json.value(QStringLiteral("same")).toString().toLatin1());
    m_given = QByteArray::fromHex(json.value(QStringLiteral("given")).toString().toLatin1());
    m_waiting = marks(json.value(QStringLiteral("waiting")));
    m_past = marks(json.value(QStringLiteral("past")));
    if (const QJsonObject taken = json.value(QStringLiteral("taken")).toObject(); !taken.isEmpty()) {
        Taken out;
        out.turn = taken.value(QStringLiteral("turn")).toInt();
        out.random = QByteArray::fromHex(taken.value(QStringLiteral("random")).toString().toLatin1());
        out.from = QByteArray::fromHex(taken.value(QStringLiteral("from")).toString().toLatin1());
        out.number = taken.value(QStringLiteral("number")).toInt();
        out.alone = taken.value(QStringLiteral("alone")).toBool();
        m_taken = out;
    }
}

void KeptWorld::called(const QString& folder)
{
    if (!folder.isEmpty() && SafeNames::isPlain(folder) && !m_folders.contains(folder))
        m_folders.append(folder);
}

bool KeptWorld::write()
{
    QJsonObject json{ { QStringLiteral("format"), 1 },
                      { QStringLiteral("folder"), m_folder },
                      { QStringLiteral("folders"), QJsonArray::fromStringList(m_folders) },
                      { QStringLiteral("same"), QString::fromLatin1(m_same.toHex()) },
                      { QStringLiteral("given"), QString::fromLatin1(m_given.toHex()) },
                      { QStringLiteral("waiting"), marks(m_waiting) },
                      { QStringLiteral("past"), marks(m_past) } };
    if (m_taken) {
        json.insert(QStringLiteral("taken"), QJsonObject{ { QStringLiteral("turn"), m_taken->turn },
                                                          { QStringLiteral("random"), QString::fromLatin1(m_taken->random.toHex()) },
                                                          { QStringLiteral("from"), QString::fromLatin1(m_taken->from.toHex()) },
                                                          { QStringLiteral("number"), m_taken->number },
                                                          { QStringLiteral("alone"), m_taken->alone } });
    }
    return QDir().mkpath(QFileInfo(m_note).path()) && KeptFile::save(m_note, QJsonDocument(json).toJson(QJsonDocument::Compact)).isEmpty() && flushFile(m_note);
}

QString KeptWorld::home(const QString& folder) const
{
    return m_home + QLatin1Char('/') + folder;
}

KeptWorld::Where KeptWorld::where() const
{
    if (!m_readable)
        return Where::Unclear;
    if (m_folder.isEmpty())
        return Where::Home;
    const bool there = QFileInfo::exists(playing() + QStringLiteral("/level.dat"));
    const bool here = QFileInfo::exists(m_home + QStringLiteral("/played/level.dat"));
    // Both: the folder there is somebody else's, or this one is. Neither: it was moved or deleted by hand.
    if (there == here)
        return Where::Unclear;
    return there ? Where::WithGame : Where::Home;
}

std::optional<Kept> KeptWorld::save(const QByteArray& mark) const
{
    const auto kept = all();
    for (const Kept& one : kept) {
        if (one.mark == mark)
            return one;
    }
    return std::nullopt;
}

bool KeptWorld::unread() const
{
    if (!all().isEmpty())
        return false;
    const auto names = QDir(saves()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    // One that was never finished holds nothing.
    return std::any_of(names.cbegin(), names.cend(), [](const QString& one) { return !one.startsWith(QLatin1String(".new-")); });
}

QString KeptWorld::freeName(const QString& wanted) const
{
    QString base = SafeNames::plain(wanted.trimmed().left(80));
    if (!SafeNames::isPlain(base))
        base = QStringLiteral("World");
    QString name = base;
    for (int i = 2; QFileInfo::exists(m_worlds + QLatin1Char('/') + name); i++)
        name = QStringLiteral("%1 (%2)").arg(base).arg(i);
    return name;
}

std::expected<Made, QString> KeptWorld::first(const QString& world, SaveList about, const Watch& watch)
{
    if (!m_readable)
        return std::unexpected(tr("Portal's note about this world can't be read right now."));
    if (StoreFiles::volumeOf(m_worlds) != StoreFiles::volumeOf(QFileInfo(m_home).path()) && QFileInfo::exists(QFileInfo(m_home).path()))
        return std::unexpected(tr("The worlds of this instance are on another drive than the instance, so this one can't be shared with friends."));
    removeUnfinished(saves());
    about.number = 1;
    about.before.clear();
    return makeSave(world, saves(), std::move(about), std::nullopt, true, watch);
}

KeptWorld::Source KeptWorld::source(const QString& folder) const
{
    if (!m_readable)
        return Source::Unclear;
    // Only begin() puts it there, and it is through before the note says so.
    if (m_taken || QFileInfo::exists(home(QStringLiteral("played/level.dat"))))
        return Source::Begun;
    // Without the folder of all the worlds nothing is said about one of them.
    if (!QFileInfo(m_worlds).isDir())
        return Source::Unclear;
    const QString at = m_worlds + QLatin1Char('/') + folder;
    if (!QFileInfo::exists(at + QStringLiteral("/level.dat")) && !QFileInfo::exists(at + QStringLiteral("/level.dat_old")))
        return Source::Gone;
    const auto kept = all();
    if (kept.isEmpty())
        return unread() ? Source::Unclear : Source::There;
    if (isExactly(kept.constLast(), at))
        return Source::There;
    // It may have been played since. The land tells, and that a world only gets older.
    const WorldSpace::LevelFacts now = WorldSpace::readLevel(at);
    const WorldSpace::LevelFacts then = WorldSpace::readLevel(kept.constLast().world());
    // The seed can be in a file of its own. Read from only one of the two, it says nothing about the other.
    if (!now.valid || !then.valid || (now.seed == 0) != (then.seed == 0))
        return Source::Unclear;
    return now.seed == then.seed && (now.time == 0 || now.time >= then.time) ? Source::There : Source::Other;
}

KeptWorld::PutAway KeptWorld::begin(const QString& world, const QByteArray& mark)
{
    const QFileInfo info(world);
    if (QDir(info.path()).absolutePath() != QDir(m_worlds).absolutePath())
        return { tr("The world isn't among the worlds of this instance."), false };
    const Source from = source(info.fileName());
    if (from == Source::Begun && (m_taken || m_folder.isEmpty()))
        return {};
    if (!m_readable || !save(mark))
        return { tr("The first copy of the world isn't complete."), false };
    if (from == Source::Begun) {
        // Cut off between the move and the note. What has its name among the worlds by now is none of this.
        m_same = mark;
        m_folder.clear();
        m_given.clear();
        return { write() ? QString() : tr("Portal can't write its note about this world."), false };
    }
    if (from != Source::There)
        return { tr("The folder of this world isn't where Portal left it."), false };
    m_folder = info.fileName();
    called(m_folder);
    m_waiting.clear();
    if (!write())
        return { tr("Portal can't save its data about this world."), false };
    return accepted(mark);
}

KeptWorld::CalledOff KeptWorld::callOff(const QString& folder, const QString& name, const Watch& watch)
{
    const Source from = source(folder);
    if (from == Source::Unclear)
        return { tr("The folder of this world isn't where Portal left it.") };
    if (from == Source::There || (from == Source::Begun && m_taken && QFileInfo::exists(playing() + QStringLiteral("/level.dat"))))
        return {};
    // The world itself, which was only moved: it goes back as it is, under the name its folder had.
    if (const QString played = home(QStringLiteral("played")); QFileInfo::exists(played + QStringLiteral("/level.dat"))) {
        if (!QDir().mkpath(m_worlds) || !moveFolder(played, m_worlds + QLatin1Char('/') + freeName(folder)))
            return { tr("The world can't be put away. Something has its folder open.") };
        return {};
    }
    removeUnfinished(saves());
    const auto kept = all();
    if (kept.isEmpty()) {
        if (unread())
            return { tr("That state of the world isn't on this PC.") };
        return {};
    }
    const auto made = asOwnWorld(kept.constFirst(), name, watch);
    if (!made)
        return { made.error().isEmpty() ? tr("The world can't be put into Minecraft's list.") : made.error() };
    return { {}, true };
}

KeptWorld::Opened KeptWorld::open(const Taken& taken, const QString& uuid, const QString& name, const Watch& watch)
{
    Opened out;
    const Where place = where();
    if (place == Where::Unclear) {
        out.problem = tr("The folder of this world isn't where Portal left it.");
        return out;
    }
    if (place == Where::WithGame) {
        // Interrupted after it was given to the game, or played already this evening: it is ready as it is.
        if (m_taken && m_taken->random == taken.random)
            return out;
        out.problem = tr("The last session isn't saved yet.");
        return out;
    }
    const auto from = save(taken.from);
    if (!from) {
        out.problem = tr("The latest save of this world isn't on this PC yet.");
        return out;
    }
    m_taken = taken;
    m_folder.clear();
    if (!write()) {
        out.problem = tr("Portal can't save its data about this world.");
        return out;
    }
    // The dates can be trusted: nothing but this function ever wrote into it since, and it dates a file last.
    const QString played = home(QStringLiteral("played"));
    out.problem = bringTo(*from, played, !m_same.isEmpty(), watch);
    if (!out.problem.isEmpty())
        return out;
    out.host = setHost(played, uuid);
    if (out.host != HostTrouble::None)
        return out;
    m_folder = freeName(name);
    called(m_folder);
    m_same.clear();
    m_given = looksLike(played);
    if (!QDir().mkpath(m_worlds) || !write()) {
        out.problem = tr("Portal can't save its data about this world.");
        return out;
    }
    if (!moveFolder(played, playing()))
        out.problem = tr("The world can't be put into Minecraft's list. Something has its folder open.");
    return out;
}

bool KeptWorld::forgetTaking()
{
    if (!m_readable || !m_waiting.isEmpty() || (!m_folder.isEmpty() && QFileInfo::exists(playing())))
        return false;
    m_taken.reset();
    m_folder.clear();
    return write();
}

bool KeptWorld::lost() const
{
    // Without the folder of all the worlds nothing is said about one of them: it may be back in a moment.
    return m_readable && m_taken && !m_folder.isEmpty() && QFileInfo(m_worlds).isDir() && !QFileInfo::exists(playing()) && !QFileInfo::exists(home(QStringLiteral("played/level.dat")));
}

bool KeptWorld::untouched() const
{
    return m_taken && m_waiting.isEmpty() && !m_given.isEmpty() && where() == Where::WithGame && WorldSpace::lockOf(playing()) != WorldSpace::Lock::Held
           && looksLike(playing()) == m_given;
}

QString KeptWorld::putBack()
{
    if (!untouched())
        return tr("Something was changed in this world.");
    const QString played = home(QStringLiteral("played"));
    if (!removeFolder(played))
        return tr("An old folder of this world is in the way.");
    if (!moveFolder(playing(), played))
        return tr("The world can't be saved because another program has its folder open.");
    // Only its host differs from that save, in files that carry the date of that.
    m_same = m_taken->from;
    m_taken.reset();
    m_folder.clear();
    m_given.clear();
    return write() ? QString() : tr("Portal can't save its data about this world.");
}

std::expected<Made, QString> KeptWorld::goBack(const Taken& taken, const Kept& to, SaveList about, const Watch& watch)
{
    if (!m_readable || where() != Where::Home || !m_waiting.isEmpty())
        return std::unexpected(tr("The folder of this world isn't where Portal left it."));
    removeUnfinished(saves());
    about.number = taken.number + 1;
    about.before = taken.from;
    auto made = makeSave(to.world(), saves(), std::move(about), to, false, watch);
    if (!made)
        return made;
    m_taken = taken;
    m_folder.clear();
    m_waiting = { made->save.mark };
    if (!write())
        return std::unexpected(tr("Portal can't save its data about this world."));
    return made;
}

bool KeptWorld::nowTaken(int turn, const QByteArray& random)
{
    if (!m_taken || !m_taken->alone)
        return false;
    m_taken->turn = turn;
    m_taken->random = random;
    m_taken->alone = false;
    return write();
}

std::expected<Made, QString> KeptWorld::close(SaveList about, bool thorough, const Watch& watch)
{
    if (!m_taken || where() != Where::WithGame)
        return std::unexpected(tr("The folder of this world isn't where Portal left it."));
    const auto from = save(m_waiting.isEmpty() ? m_taken->from : m_waiting.constLast());
    if (!from)
        return std::unexpected(tr("The save this session started from is missing, so Portal can't check whether everything is there."));
    removeUnfinished(saves());
    about.number = m_taken->number + 1;
    about.before = m_taken->from;
    auto made = makeSave(playing(), saves(), std::move(about), from, thorough, watch);
    if (!made)
        return made;
    if (!m_waiting.contains(made->save.mark)) {
        m_waiting.append(made->save.mark);
        if (!write())
            return std::unexpected(tr("Portal can't save its data about this world."));
    }
    return made;
}

KeptWorld::PutAway KeptWorld::accepted(const QByteArray& mark)
{
    const auto kept = save(mark);
    if (!m_readable || !kept)
        return { tr("That save of the world isn't on this PC."), false };
    const Where place = where();
    // The evening is whole among the saves, so it counts without its folder.
    const bool folderless = lost();
    if (place == Where::Unclear && !folderless)
        return { tr("The folder of this world isn't where Portal left it."), false };
    bool playedOn = false;
    if (place == Where::WithGame) {
        const QString played = home(QStringLiteral("played"));
        playedOn = WorldSpace::lockOf(playing()) != WorldSpace::Lock::Free || !isExactly(*kept, playing());
        if (!playedOn) {
            if (!removeFolder(played))
                return { tr("An old folder of this world is in the way."), false };
            if (!QDir().mkpath(m_home) || !moveFolder(playing(), played))
                return { tr("The world can't be saved because another program has its folder open."), false };
        }
    }
    // What came before it this evening is in it.
    const qsizetype at = m_waiting.indexOf(mark);
    if (at > 0)
        m_past += m_waiting.first(at);
    m_waiting = at >= 0 ? m_waiting.sliced(at + 1) : QList<QByteArray>();
    if (playedOn) {
        m_taken = Taken{ 0, {}, mark, kept->list.number, true };
    } else {
        // A state that was never played has not been in the folder at home.
        if (folderless)
            m_same.clear();
        else if (!m_folder.isEmpty())
            m_same = mark;
        m_taken.reset();
        m_folder.clear();
        m_given.clear();
    }
    if (!write())
        return { tr("Portal can't save its data about this world."), playedOn };
    return { {}, playedOn };
}

KeptWorld::GivenUp KeptWorld::giveUp(const QString& name)
{
    const Where place = where();
    const bool folderless = lost();
    if (!m_taken || (place == Where::Unclear && !folderless))
        return { tr("The folder of this world isn't where Portal left it.") };
    GivenUp out;
    if (place == Where::Home || folderless) {
        if (folderless && !m_waiting.isEmpty()) {
            // What was put away of the evening is all there is of it.
            const auto kept = save(m_waiting.constLast());
            if (kept) {
                if (const auto made = asOwnWorld(*kept, name); !made)
                    return { made.error() };
            }
            out.own = kept.has_value();
            out.unreadable = !kept;
        } else if (!m_folder.isEmpty() && !m_waiting.isEmpty()) {
            // Portal was cut off after the folder came home and before that was written down: the evening is in it.
            if (const QString problem = letOut(home(QStringLiteral("played")), name); !problem.isEmpty())
                return { problem };
            out.own = true;
        }
        // Otherwise an earlier state that was to become the newest, or nothing: there is no evening in it.
        if (folderless || out.own)
            m_same.clear();
        m_taken.reset();
        m_folder.clear();
        m_past += m_waiting;
        m_waiting.clear();
        if (!write())
            out.problem = tr("Portal can't save its data about this world.");
        return out;
    }
    if (WorldSpace::lockOf(playing()) == WorldSpace::Lock::Held)
        return { tr("The world is still open in Minecraft.") };
    // It is among the player's worlds already, so it only gets another name and stops being the shared one.
    if (const QString problem = letOut(playing(), name); !problem.isEmpty())
        return { problem };
    out.own = true;
    m_taken.reset();
    m_folder.clear();
    m_same.clear();
    m_given.clear();
    // Older states of the same evening, which the folder holds.
    m_past += m_waiting;
    m_waiting.clear();
    if (!write())
        out.problem = tr("Portal can't save its data about this world.");
    return out;
}

// The folder itself becomes a world of the player's own.
QString KeptWorld::letOut(const QString& folder, const QString& name)
{
    const QString to = m_worlds + QLatin1Char('/') + freeName(name);
    if (!QDir().mkpath(m_worlds) || !moveFolder(folder, to))
        return tr("The world can't be saved because another program has its folder open.");
    nameWorld(to, name);
    return {};
}

std::expected<QString, QString> KeptWorld::asOwnWorld(const Kept& save, const QString& name, const Watch& watch, const QString& asked)
{
    const QString work = home(QStringLiteral("own"));
    if (!removeFolder(work))
        return std::unexpected(tr("An old folder of this world is in the way."));
    if (const QString problem = bringTo(save, work, false, watch); !problem.isEmpty()) {
        removeFolder(work);
        return std::unexpected(problem);
    }
    nameWorld(work, name);
    const QString to = m_worlds + QLatin1Char('/') + freeName(name);
    // Before the folder is among the worlds: from then on it can be told apart, whatever the power does.
    if (!writeOwnNote(work, save, asked) || !QDir().mkpath(m_worlds) || !moveFolder(work, to)) {
        removeFolder(work);
        return std::unexpected(tr("The world can't be put into Minecraft's list."));
    }
    return to;
}

KeptWorld::Tidied KeptWorld::tidy(const QSet<QByteArray>& line)
{
    Tidied out;
    if (!m_readable || line.isEmpty())
        return out;
    const QList<Kept> kept = all();
    QSet<QByteArray> needed(m_waiting.begin(), m_waiting.end());
    if (m_taken)
        needed.insert(m_taken->from);
    const auto known = [&](const Kept& one) { return line.contains(one.mark) || m_past.contains(one.mark); };
    for (const Kept& one : kept) {
        if (!known(one) && !needed.contains(one.mark))
            out.strangers.append(one);
    }
    // The newest of the line that is really whole. Without one nothing goes. It is read from the drive, so only when there is
    // something to remove.
    int newest = 0;
    if (kept.size() - out.strangers.size() > 3 || !m_past.isEmpty()) {
        for (const Kept& one : kept) {
            if (line.contains(one.mark) && verify(one).isEmpty()) {
                newest = one.list.number;
                break;
            }
        }
    }
    if (newest == 0)
        return out;
    int stay = 0;
    for (const Kept& one : kept) {
        if (!known(one) || needed.contains(one.mark))
            continue;
        if (line.contains(one.mark) ? one.list.number >= newest || ++stay < 3 : one.list.number > newest)
            continue;
        if (drop(one))
            out.removed++;
    }
    return out;
}

bool KeptWorld::drop(const Kept& save)
{
    // Out of the way in one step, so a power cut leaves no half save behind.
    const QString gone = saves() + QStringLiteral("/.new-gone-") + QFileInfo(save.folder).fileName();
    if (!moveFolder(save.folder, gone) || !removeFolder(gone))
        return false;
    if (m_past.removeAll(save.mark) > 0)
        write();
    return true;
}

}  // namespace WorldKeep
