// SPDX-License-Identifier: GPL-3.0-only
#include "WorldSave.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QLocale>
#include <QScopeGuard>
#include <QSet>
#include <QStorageInfo>
#include <QThread>
#include <QtEndian>

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "FileSystem.h"
#include "SafeNames.h"
#include "store/StoreFiles.h"
#include "worldspace/Nbt.h"
#include "worldspace/Region.h"
#include "worldspace/WorldFiles.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace WorldKeep {

namespace {

constexpr quint32 kMagic = 0x50575331;  // PWS1
const QString kUnfinished = QStringLiteral(".new-");
const QString kOwnNote = QStringLiteral("portal-world.json");

QString tr(const char* text)
{
    return QCoreApplication::translate("WorldKeep", text);
}

// A count, said with each language's own forms ("%Ln files").
QString tr(const char* text, const char* comment, qsizetype n)
{
    return QCoreApplication::translate("WorldKeep", text, comment, static_cast<int>(n));
}

std::unexpected<QString> stopped()
{
    return std::unexpected(QString());
}

QByteArray sha256(QByteArrayView bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

qint64 piecesOf(qint64 size)
{
    return (size + kPiece - 1) / kPiece;
}

struct Entry {
    QString path;
    qint64 size = 0;
    qint64 modified = 0;
    bool operator==(const Entry& other) const = default;
};

struct Walked {
    QList<Entry> files;  // by path
    QStringList stays;
    // The first link: what is behind one may be anywhere.
    QString link;
};

void walk(const QString& top, const QString& below, const QSet<QString>& home, Walked* out)
{
    const QString here = below.isEmpty() ? top : top + QLatin1Char('/') + below;
    const auto entries = QDir(here).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const QFileInfo& info : entries) {
        const QString path = below.isEmpty() ? info.fileName() : below + QLatin1Char('/') + info.fileName();
        if (info.isSymLink() || info.isJunction()) {
            if (out->link.isEmpty())
                out->link = path;
        } else if (info.isDir()) {
            walk(top, path, home, out);
        } else if (info.isFile()) {
            // The game makes the one anew each time, and the other is about this copy alone.
            if (path == QLatin1String("session.lock") || path == kOwnNote)
                continue;
            if (home.contains(path) || !travels(path))
                out->stays.append(path);
            else
                out->files.append({ path, info.size(), info.lastModified().toMSecsSinceEpoch() });
        }
    }
}

Walked walk(const QString& world)
{
    Walked out;
    // What a mod draws again by itself is as big as the world and different on every PC.
    const QStringList farView = WorldSpace::contentOf(world).farView;
    walk(world, {}, QSet<QString>(farView.begin(), farView.end()), &out);
    std::sort(out.files.begin(), out.files.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; });
    return out;
}

bool setModified(const QString& path, qint64 modified)
{
    QFile file(path);
    return file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::fromMSecsSinceEpoch(modified), QFileDevice::FileModificationTime);
}

// Copies and sums up in one go, so what the list says is what was written.
std::optional<QList<QByteArray>> copyCounted(const QString& from, const QString& to, qint64 size, const std::function<bool(qint64)>& went, QString* why)
{
    QFile in(from);
    QFile out(to);
    if (!in.open(QIODevice::ReadOnly)) {
        *why = in.errorString();
        return std::nullopt;
    }
    if (!out.open(QIODevice::WriteOnly)) {
        *why = out.errorString();
        return std::nullopt;
    }
    QList<QByteArray> pieces;
    pieces.reserve(piecesOf(size));
    qint64 done = 0;
    while (done < size) {
        const QByteArray bytes = in.read(std::min(kPiece, size - done));
        if (bytes.size() != std::min(kPiece, size - done)) {
            *why = in.error() == QFileDevice::NoError ? tr("It became shorter while it was read.") : in.errorString();
            return std::nullopt;
        }
        if (out.write(bytes) != bytes.size()) {
            *why = out.errorString();
            return std::nullopt;
        }
        pieces.append(sha256(bytes));
        done += bytes.size();
        if (!went(bytes.size()))
            return std::nullopt;
    }
    if (!out.flush()) {
        *why = out.errorString();
        return std::nullopt;
    }
    return pieces;
}

// Another name for a file that is never changed again, or a copy where the drive has no such thing.
bool sameFile(const QString& from, const QString& to)
{
    if (StoreFiles::link(from, to) == StoreFiles::Link::Made)
        return true;
    const qint64 modified = QFileInfo(from).lastModified().toMSecsSinceEpoch();
    QFile::remove(to);
    return QFile::copy(from, to) && setModified(to, modified) && flushFile(to);
}

void flushFolder(const QString& path)
{
#ifndef Q_OS_WIN
    if (const int folder = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC); folder >= 0) {
        ::fsync(folder);
        ::close(folder);
    }
#else
    // Windows writes the names of a drive together with the next file that is flushed.
    Q_UNUSED(path)
#endif
}

QString saveName(int number, const QByteArray& mark)
{
    return QStringLiteral("%1-%2").arg(number, 6, 10, QLatin1Char('0')).arg(QString::fromLatin1(mark.toHex().first(12)));
}

QString freshFolder(const QString& saves)
{
    return saves + QLatin1Char('/') + kUnfinished + QString::number(QRandomGenerator::global()->generate(), 16);
}

// From here on it is a save. One with the same mark that is there already is the same save.
std::expected<Kept, QString> finish(const QString& work, const QString& saves, const SaveList& list, const QByteArray& bytes)
{
    Kept out;
    out.list = list;
    out.mark = markOf(bytes);
    out.folder = saves + QLatin1Char('/') + saveName(list.number, out.mark);
    const QString listPath = work + QStringLiteral("/list");
    QFile file(listPath);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.flush())
        return std::unexpected(tr("The list of the world's files could not be written: %1").arg(file.errorString()));
    file.close();
    if (!flushFile(listPath))
        return std::unexpected(tr("The drive did not take the list of the world's files."));
    if (QFileInfo::exists(out.folder)) {
        if (const auto there = openSave(out.folder); there && there->mark == out.mark && verify(*there).isEmpty())
            return *there;
        // It has the name and is not whole, so nothing is lost with it.
        if (!removeFolder(out.folder))
            return std::unexpected(tr("A damaged copy is in the way and can't be removed."));
    }
    // A virus scanner can hold a new file for a moment.
    for (int attempt = 0; attempt < 6; attempt++) {
        if (attempt > 0)
            QThread::msleep(80 * attempt);
        if (!QDir().rename(work, out.folder))
            continue;
        // Others are told of it next, so its name has to be on the drive as well.
        flushFolder(saves);
        flushFile(out.folder + QStringLiteral("/list"));
        return out;
    }
    return std::unexpected(tr("The finished copy could not get its name. Something has it open."));
}

bool roomFor(const QString& folder, qint64 bytes, QString* why)
{
    // Some is left for everything else that goes on.
    constexpr qint64 Spare = 256LL * 1024 * 1024;
    const qint64 free = QStorageInfo(folder).bytesAvailable();
    if (free < 0 || free >= bytes + Spare)
        return true;
    *why = tr("There is not enough room on this drive: %1 more is needed.").arg(QLocale().formattedDataSize(bytes + Spare - free));
    return false;
}

}  // namespace

qint64 SaveList::bytes() const
{
    qint64 out = 0;
    for (const SavedFile& file : files)
        out += file.size;
    return out;
}

// Whether Windows can have a file of this name. Asked on every system: a world made on Linux goes to friends on Windows,
// and their launcher would turn down the whole save for one name.
static bool goesOnWindows(const QString& name)
{
    static const QRegularExpression never(QStringLiteral("[\\x00-\\x1f<>:\"\\\\|?*]|[. ]$"));
    static const QRegularExpression device(QStringLiteral("^(con|prn|aux|nul|conin\\$|conout\\$|(com|lpt)[0-9\\x{b9}\\x{b2}\\x{b3}])\\s*(\\..*)?$"), QRegularExpression::CaseInsensitiveOption);
    return !never.match(name).hasMatch() && !device.match(name).hasMatch();
}

bool travels(const QString& path)
{
    if (path.isEmpty() || path.size() > kLongestPath || !SafeNames::isPlainPath(path) || path.count(QLatin1Char('/')) > 24)
        return false;
    const QStringList parts = path.split(QLatin1Char('/'));
    if (!std::all_of(parts.begin(), parts.end(), goesOnWindows))
        return false;
    static const QSet<QString> programs{ QStringLiteral("exe"),  QStringLiteral("dll"), QStringLiteral("com"),   QStringLiteral("scr"), QStringLiteral("bat"),
                                         QStringLiteral("cmd"),  QStringLiteral("ps1"), QStringLiteral("psm1"),  QStringLiteral("vbs"), QStringLiteral("vbe"),
                                         QStringLiteral("jse"),  QStringLiteral("wsf"), QStringLiteral("hta"),   QStringLiteral("msi"), QStringLiteral("msix"),
                                         QStringLiteral("lnk"),  QStringLiteral("url"), QStringLiteral("pif"),   QStringLiteral("cpl"), QStringLiteral("reg"),
                                         QStringLiteral("jar"),  QStringLiteral("class"), QStringLiteral("so"),  QStringLiteral("dylib"), QStringLiteral("sh"),
                                         QStringLiteral("command"), QStringLiteral("desktop"), QStringLiteral("app"), QStringLiteral("scf"),
                                         // Windows opens these, or calls somewhere when a folder with one is only looked at.
                                         QStringLiteral("library-ms"), QStringLiteral("searchconnector-ms"), QStringLiteral("search-ms"), QStringLiteral("settingcontent-ms"),
                                         QStringLiteral("jnlp"), QStringLiteral("wsh"), QStringLiteral("msc"), QStringLiteral("chm"), QStringLiteral("application"),
                                         QStringLiteral("appref-ms"), QStringLiteral("py"), QStringLiteral("pyw"), QStringLiteral("xll"), QStringLiteral("appimage") };
    return !programs.contains(path.section(QLatin1Char('.'), -1).toLower()) || !path.section(QLatin1Char('/'), -1).contains(QLatin1Char('.'));
}

QByteArray writeList(const SaveList& list)
{
    QByteArray out;
    QDataStream stream(&out, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    const auto put = [&stream](const QByteArray& bytes) {
        stream << quint32(bytes.size());
        stream.writeRawData(bytes.constData(), bytes.size());
    };
    stream << kMagic;
    put(list.world.toUtf8());
    stream << qint32(list.number);
    put(list.before);
    stream << qint32(list.dataVersion);
    put(list.game);
    stream << quint32(list.files.size());
    for (const SavedFile& file : list.files) {
        put(file.path.toUtf8());
        stream << file.size << file.modified;
        for (const QByteArray& piece : file.pieces)
            stream.writeRawData(piece.constData(), kMark);
    }
    return out;
}

QByteArray markOf(QByteArrayView listBytes)
{
    return sha256(listBytes);
}

std::expected<SaveList, QString> readList(QByteArrayView bytes)
{
    const auto bad = [] { return std::unexpected(tr("The list of the world's files makes no sense.")); };
    if (bytes.size() > kLongestList)
        return bad();
    const QByteArray raw = QByteArray::fromRawData(bytes.data(), bytes.size());
    QDataStream stream(raw);
    stream.setVersion(QDataStream::Qt_6_0);
    SaveList out;
    quint32 magic = 0;
    QByteArray world;
    qint32 number = 0;
    qint32 dataVersion = 0;
    quint32 count = 0;
    const auto take = [&stream, &raw](QByteArray* bytes) {
        quint32 size = 0;
        stream >> size;
        // Asked before there is room made for it.
        if (stream.status() != QDataStream::Ok || size > raw.size() - stream.device()->pos()) {
            stream.setStatus(QDataStream::ReadCorruptData);
            return;
        }
        bytes->resize(size);
        stream.readRawData(bytes->data(), static_cast<int>(size));
    };
    stream >> magic;
    take(&world);
    stream >> number;
    take(&out.before);
    stream >> dataVersion;
    take(&out.game);
    stream >> count;
    if (stream.status() != QDataStream::Ok || magic != kMagic || world.isEmpty() || world.size() > 64 || number < 1 || out.game.size() > 2 * 1024 * 1024 ||
        (!out.before.isEmpty() && out.before.size() != kMark) || count == 0 || count > kMostFiles)
        return bad();
    out.world = QString::fromUtf8(world);
    out.number = number;
    out.dataVersion = dataVersion;
    qint64 total = 0;
    // As Windows sees them: two names that differ only in case are one file there.
    QSet<QString> files;
    QSet<QString> folders;
    QString last;
    bool level = false;
    for (quint32 i = 0; i < count; i++) {
        SavedFile file;
        QByteArray path;
        take(&path);
        stream >> file.size >> file.modified;
        file.path = QString::fromUtf8(path);
        if (stream.status() != QDataStream::Ok || file.path.toUtf8() != path || !travels(file.path) || file.size < 0 || file.size > kMostBytes - total)
            return bad();
        if (i > 0 && !(last < file.path))
            return bad();
        last = file.path;
        total += file.size;
        const QString flat = file.path.toCaseFolded();
        if (files.contains(flat) || folders.contains(flat) || flat == QLatin1String("session.lock"))
            return bad();
        files.insert(flat);
        for (qsizetype slash = flat.indexOf(QLatin1Char('/')); slash >= 0; slash = flat.indexOf(QLatin1Char('/'), slash + 1)) {
            const QString folder = flat.first(slash);
            if (files.contains(folder))
                return bad();
            folders.insert(folder);
        }
        level = level || file.path == QLatin1String("level.dat");
        const qint64 pieces = piecesOf(file.size);
        if (pieces * kMark > raw.size() - stream.device()->pos())
            return bad();
        file.pieces.reserve(pieces);
        for (qint64 p = 0; p < pieces; p++) {
            QByteArray piece(kMark, Qt::Uninitialized);
            if (stream.readRawData(piece.data(), kMark) != kMark)
                return bad();
            file.pieces.append(piece);
        }
        out.files.append(file);
    }
    // Exactly what this launcher would have written, or it could mean two things.
    if (!level || !stream.atEnd() || writeList(out) != raw)
        return bad();
    return out;
}

bool flushFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite))
        return false;
#ifdef Q_OS_WIN
    return FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()))) != 0;
#else
    return ::fsync(file.handle()) == 0;
#endif
}

bool isExactly(const Kept& save, const QString& played)
{
    const Walked there = walk(played);
    return there.link.isEmpty() && std::equal(there.files.begin(), there.files.end(), save.list.files.begin(), save.list.files.end(), [](const Entry& a, const SavedFile& b) {
               return a.path == b.path && a.size == b.size && a.modified == b.modified;
           });
}

bool removeFolder(const QString& folder)
{
    namespace fs = std::filesystem;
#ifdef Q_OS_WIN
    const fs::path top(QDir::toNativeSeparators(QDir(folder).absolutePath()).toStdWString());
#else
    const fs::path top(QFile::encodeName(QDir(folder).absolutePath()).toStdString());
#endif
    std::error_code error;
    if (fs::symlink_status(top, error).type() == fs::file_type::not_found)
        return true;
    for (int attempt = 0; attempt < 4; attempt++) {
        if (attempt > 0)
            QThread::msleep(100 * attempt);
        error.clear();
        // Of a link only the link itself goes.
        fs::remove_all(top, error);
        if (!error)
            return true;
    }
    return false;
}

void removeUnfinished(const QString& saves)
{
    const auto names = QDir(saves).entryList({ kUnfinished + QLatin1Char('*') }, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const QString& name : names)
        removeFolder(saves + QLatin1Char('/') + name);
}

std::expected<Kept, QString> openSave(const QString& folder)
{
    QFile file(folder + QStringLiteral("/list"));
    if (!file.open(QIODevice::ReadOnly) || file.size() > kLongestList)
        return std::unexpected(tr("The list of the world's files can't be read."));
    const QByteArray bytes = file.readAll();
    auto list = readList(bytes);
    if (!list)
        return std::unexpected(list.error());
    Kept out;
    out.folder = folder;
    out.list = std::move(*list);
    out.mark = markOf(bytes);
    // The name carries the mark, so a list that was damaged and still reads well is found out.
    if (QFileInfo(folder).fileName() != saveName(out.list.number, out.mark))
        return std::unexpected(tr("The list of the world's files was changed."));
    return out;
}

QList<Kept> savesIn(const QString& saves, QList<int>* closed)
{
    QList<Kept> out;
    const auto names = QDir(saves).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
    for (const QString& name : names) {
        if (name.startsWith(kUnfinished))
            continue;
        if (auto save = openSave(saves + QLatin1Char('/') + name))
            out.append(std::move(*save));
        else {
            qWarning() << "A save of a shared world can't be used:" << name << save.error();
            if (closed)
                closed->append(name.section(QLatin1Char('-'), 0, 0).toInt());
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Kept& a, const Kept& b) { return a.list.number > b.list.number; });
    return out;
}

QString verify(const Kept& save, const Watch& watch)
{
    const qint64 total = save.list.bytes();
    qint64 done = 0;
    for (const SavedFile& one : save.list.files) {
        QFile file(save.world() + QLatin1Char('/') + one.path);
        if (!file.open(QIODevice::ReadOnly) || file.size() != one.size)
            return tr("%1 is missing or cut short.").arg(one.path);
        for (const QByteArray& piece : one.pieces) {
            if (watch.stopped())
                return tr("It was stopped.");
            const QByteArray bytes = file.read(kPiece);
            if (sha256(bytes) != piece)
                return tr("%1 is damaged.").arg(one.path);
            done += bytes.size();
            watch.say(done, total);
        }
    }
    return {};
}

std::expected<Made, QString> makeSave(const QString& world, const QString& saves, SaveList about, const std::optional<Kept>& before, bool thorough, const Watch& watch)
{
    if (WorldSpace::lockOf(world) == WorldSpace::Lock::Held)
        return std::unexpected(tr("The world is still open in Minecraft."));
    const Walked found = walk(world);
    if (!found.link.isEmpty())
        return std::unexpected(tr("%1 is a link to another place, and what is there can't be kept with the world.").arg(found.link));
    if (found.files.size() > kMostFiles)
        return std::unexpected(tr("The world has too many files."));
    if (!QDir().mkpath(saves))
        return std::unexpected(tr("The folder for the world's copies can't be made."));

    QHash<QString, const SavedFile*> known;
    if (before) {
        for (const SavedFile& file : before->list.files)
            known.insert(file.path, &file);
    }
    const auto unchanged = [&](const Entry& file) -> const SavedFile* {
        const SavedFile* old = known.value(file.path);
        return old && old->size == file.size && old->modified == file.modified && QFileInfo(before->world() + QLatin1Char('/') + file.path).size() == file.size ? old : nullptr;
    };
    qint64 total = 0;
    qint64 all = 0;
    for (const Entry& file : found.files) {
        all += file.size;
        if (!unchanged(file))
            total += file.size;
    }
    if (all > kMostBytes)
        return std::unexpected(tr("The world is too big to be shared with friends."));
    QString why;
    if (!roomFor(saves, total, &why))
        return std::unexpected(why);

    const QString work = freshFolder(saves);
    auto cleanUp = qScopeGuard([&] { removeFolder(work); });
    Made out;
    out.stays = found.stays;
    about.files.clear();
    QStringList changed;
    qint64 done = 0;
    for (const Entry& file : found.files) {
        if (watch.stopped())
            return stopped();
        const QString to = work + QStringLiteral("/world/") + file.path;
        if (!QDir().mkpath(QFileInfo(to).path()))
            return std::unexpected(tr("The folder for the world's copies can't be written to."));
        if (const SavedFile* old = unchanged(file)) {
            if (!sameFile(before->world() + QLatin1Char('/') + file.path, to))
                return std::unexpected(tr("%1 could not be kept.").arg(file.path));
            about.files.append(*old);
            continue;
        }
        const auto pieces = copyCounted(world + QLatin1Char('/') + file.path, to, file.size,
                                        [&](qint64 went) {
                                            done += went;
                                            watch.say(done, total);
                                            return !watch.stopped();
                                        },
                                        &why);
        if (watch.stopped())
            return stopped();
        if (!pieces)
            return std::unexpected(tr("%1 could not be kept: %2").arg(file.path, why));
        if (!setModified(to, file.modified) || !flushFile(to))
            return std::unexpected(tr("The drive did not take %1.").arg(file.path));
        out.fresh += file.size;
        changed.append(file.path);
        about.files.append({ file.path, file.size, file.modified, *pieces });
    }
    // Somebody wrote into it meanwhile: half of it is from before and half from after.
    if (walk(world).files != found.files || WorldSpace::lockOf(world) == WorldSpace::Lock::Held)
        return std::unexpected(tr("The world changed while it was being kept."));

    // Looked at in the copy, which is what the others get.
    out.damage = damageOf(work + QStringLiteral("/world"), before, before ? std::optional(changed) : std::nullopt, thorough, watch);
    if (watch.stopped())
        return stopped();
    about.dataVersion = WorldSpace::readLevel(work + QStringLiteral("/world")).dataVersion;
    const QByteArray bytes = writeList(about);
    if (!readList(bytes))
        return std::unexpected(tr("The world has files with names that not every PC can keep."));
    auto save = finish(work, saves, about, bytes);
    if (!save)
        return std::unexpected(save.error());
    out.save = std::move(*save);
    return out;
}

// A game never takes these away.
static bool mustStay(const QString& path)
{
    return path.endsWith(QLatin1String(".mca")) || path == QLatin1String("level.dat") ||
           (path.endsWith(QLatin1String(".dat")) && (path.startsWith(QLatin1String("playerdata/")) || path.startsWith(QLatin1String("players/data/"))));
}

qint64 playedAt(const Kept& save)
{
    const auto it = std::find_if(save.list.files.cbegin(), save.list.files.cend(), [](const SavedFile& file) { return file.path == QLatin1String("level.dat"); });
    return it == save.list.files.cend() ? 0 : it->modified;
}

bool writeOwnNote(const QString& folder, const Kept& save, const QString& asked)
{
    QJsonArray files;
    for (const SavedFile& file : save.list.files) {
        if (file.size > 0 && mustStay(file.path))
            files.append(file.path);
    }
    const QByteArray bytes = QJsonDocument(QJsonObject{ { QStringLiteral("format"), 1 },
                                                        { QStringLiteral("world"), save.list.world },
                                                        { QStringLiteral("number"), save.list.number },
                                                        { QStringLiteral("mark"), QString::fromLatin1(save.mark.toHex()) },
                                                        { QStringLiteral("asked"), asked },
                                                        { QStringLiteral("at"), static_cast<double>(playedAt(save)) },
                                                        { QStringLiteral("files"), files } })
                                 .toJson(QJsonDocument::Compact);
    const QString path = folder + QLatin1Char('/') + kOwnNote;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.flush())
        return false;
    file.close();
    return flushFile(path);
}

std::optional<OwnNote> readOwnNote(const QString& folder)
{
    QFile file(folder + QLatin1Char('/') + kOwnNote);
    if (!file.open(QIODevice::ReadOnly) || file.size() > kLongestList)
        return std::nullopt;
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    OwnNote out;
    out.world = json.value(QStringLiteral("world")).toString();
    out.number = json.value(QStringLiteral("number")).toInt();
    out.mark = QByteArray::fromHex(json.value(QStringLiteral("mark")).toString().toLatin1());
    out.asked = json.value(QStringLiteral("asked")).toString();
    out.at = static_cast<qint64>(json.value(QStringLiteral("at")).toDouble());
    for (const auto& one : json.value(QStringLiteral("files")).toArray())
        out.files.append(one.toString());
    if (json.value(QStringLiteral("format")).toInt() != 1 || out.world.isEmpty() || out.mark.size() != kMark || !out.files.contains(QLatin1String("level.dat")))
        return std::nullopt;
    return out;
}

bool isWholeOwn(const QString& folder, const QString& world, const QByteArray& mark, const Watch& watch)
{
    const auto note = readOwnNote(folder);
    if (!note || note->world != world || note->mark != mark)
        return false;
    for (const QString& one : note->files) {
        const QFileInfo info(folder + QLatin1Char('/') + one);
        if (!SafeNames::isPlainPath(one) || !info.isFile() || info.size() == 0)
            return false;
    }
    return damageOf(folder, std::nullopt, std::nullopt, false, watch).isEmpty() && !watch.stopped();
}

QStringList damageOf(const QString& world, const std::optional<Kept>& before, const std::optional<QStringList>& only, bool thorough, const Watch& watch)
{
    QStringList out;
    const auto readable = [&](const QString& path) {
        QFile file(world + QLatin1Char('/') + path);
        if (!file.open(QIODevice::ReadOnly))
            return false;
        const auto bytes = WorldSpace::unpackDat(file.readAll());
        if (!bytes)
            return false;
        WorldSpace::Nbt nbt(*bytes);
        if (!nbt.enterRoot())
            return false;
        nbt.skip(WorldSpace::Nbt::Compound);
        return nbt.ok();
    };
    if (!WorldSpace::readLevel(world).valid)
        out.append(tr("What the world says about itself (level.dat) can't be read."));

    if (before) {
        int gone = 0;
        QString first;
        for (const SavedFile& file : before->list.files) {
            if (file.size > 0 && mustStay(file.path) && !QFileInfo::exists(world + QLatin1Char('/') + file.path) && gone++ == 0)
                first = file.path;
        }
        if (gone > 0)
            out.append(gone == 1 ? tr("%1 was in the world before and is gone.").arg(first) : tr("%Ln files that were in the world before are gone, the first is %1.", "", gone).arg(first));
    }

    QStringList paths;
    if (only) {
        paths = *only;
    } else {
        for (const Entry& file : walk(world).files)
            paths.append(file.path);
    }
    int broken = 0;
    QString firstBroken;
    const auto note = [&](const QString& path) {
        if (broken++ == 0)
            firstBroken = path;
    };
    for (const QString& path : std::as_const(paths)) {
        if (watch.stopped())
            return out;
        if (path.endsWith(QLatin1String(".dat")) && mustStay(path) && path != QLatin1String("level.dat")) {
            if (!readable(path))
                note(path);
            continue;
        }
        const auto place = WorldSpace::regionPlace(path.section(QLatin1Char('/'), -1));
        if (!place)
            continue;
        QFile file(world + QLatin1Char('/') + path);
        // The game makes an empty one for a place it looks at and never saves.
        if (file.size() == 0) {
            if (before && QFileInfo(before->world() + QLatin1Char('/') + path).size() > 0)
                note(path);
            continue;
        }
        if (!file.open(QIODevice::ReadOnly)) {
            note(path);
            continue;
        }
        const QByteArray head = file.read(2 * WorldSpace::SECTOR);
        const auto table = WorldSpace::RegionHead::from(head, file.size());
        if (!table) {
            note(path);
            continue;
        }
        bool fine = true;
        // One in the list that starts behind the end of the file: the drive never got the rest.
        int named = 0;
        for (int i = 0; i < WorldSpace::CHUNKS; i++)
            named += qFromBigEndian<quint32>(head.constData() + i * 4) != 0 ? 1 : 0;
        fine = named == table->chunks;
        if (fine && before && table->chunks == 0) {
            QFile old(before->world() + QLatin1Char('/') + path);
            const auto was = old.open(QIODevice::ReadOnly) ? WorldSpace::RegionHead::read(old) : std::nullopt;
            fine = !was || was->chunks == 0;
        }
        if (fine) {
            // How each chunk begins is asked always, what is in it only when the game did not end by itself.
            const QByteArray whole = thorough ? head + file.readAll() : QByteArray();
            for (int i = 0; i < WorldSpace::CHUNKS && fine; i++) {
                const auto& slot = table->table[static_cast<size_t>(i)];
                if (!slot.there())
                    continue;
                if (thorough) {
                    const auto stored = WorldSpace::storedChunk(whole, slot);
                    const auto state = stored.isEmpty() ? WorldSpace::Unpacked::State::Damaged : WorldSpace::unpackChunk(stored).state;
                    fine = state != WorldSpace::Unpacked::State::Damaged;
                    if (state == WorldSpace::Unpacked::State::Elsewhere) {
                        const QString big = WorldSpace::bigChunkName(place->x * 32 + (i & 31), place->z * 32 + (i >> 5));
                        fine = QFileInfo::exists(QFileInfo(file.fileName()).path() + QLatin1Char('/') + big);
                    }
                    continue;
                }
                const qint64 at = slot.first * WorldSpace::SECTOR;
                const QByteArray start = file.seek(at) ? file.read(5) : QByteArray();
                const qint64 length = start.size() == 5 ? qFromBigEndian<quint32>(start.constData()) : 0;
                fine = length >= 1 && length + 4 <= std::min<qint64>(slot.sectors * WorldSpace::SECTOR, file.size() - at);
            }
        }
        if (!fine)
            note(path);
    }
    if (broken > 0)
        out.append(broken == 1 ? tr("A part of the land or of a player is damaged: %1.").arg(firstBroken)
                               : tr("%Ln parts of the land or of players are damaged, the first is %1.", "", broken).arg(firstBroken));
    return out;
}

// ---- pieces

namespace {

QString pieceFile(const QString& incoming, const QByteArray& hash)
{
    const QString hex = QString::fromLatin1(hash.toHex());
    return incoming + QLatin1Char('/') + hex.first(2) + QLatin1Char('/') + hex;
}

// A save that has the same file, so nothing has to be put together for it.
struct Twins {
    explicit Twins(const QList<Kept>& have)
    {
        for (const Kept& save : have) {
            for (const SavedFile& file : save.list.files) {
                if (!file.pieces.isEmpty())
                    byFirst.insert(file.pieces.constFirst(), { &save, &file });
            }
        }
    }
    QString of(const SavedFile& file) const
    {
        if (file.pieces.isEmpty())
            return {};
        for (auto it = byFirst.constFind(file.pieces.constFirst()); it != byFirst.cend() && it.key() == file.pieces.constFirst(); ++it) {
            const auto& [save, other] = it.value();
            if (other->size == file.size && other->modified == file.modified && other->pieces == file.pieces)
                return save->world() + QLatin1Char('/') + other->path;
        }
        return {};
    }
    QMultiHash<QByteArray, std::pair<const Kept*, const SavedFile*>> byFirst;
};

}  // namespace

PieceSource::PieceSource(const QList<Kept>& saves)
{
    for (const Kept& save : saves) {
        for (const SavedFile& file : save.list.files) {
            for (qsizetype i = 0; i < file.pieces.size(); i++) {
                const qint64 offset = i * kPiece;
                m_at.tryEmplace(file.pieces.at(i), At{ save.world() + QLatin1Char('/') + file.path, offset, std::min(kPiece, file.size - offset) });
            }
        }
    }
}

QByteArray PieceSource::read(const QByteArray& hash) const
{
    const auto at = m_at.constFind(hash);
    if (at == m_at.cend())
        return {};
    QFile file(at->path);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(at->offset))
        return {};
    const QByteArray bytes = file.read(at->size);
    return sha256(bytes) == hash ? bytes : QByteArray();
}

QList<QByteArray> missingPieces(const SaveList& list, const QList<Kept>& have, const QString& incoming)
{
    const PieceSource here(have);
    QList<QByteArray> out;
    QSet<QByteArray> asked;
    for (const SavedFile& file : list.files) {
        for (const QByteArray& piece : file.pieces) {
            if (here.has(piece) || asked.contains(piece))
                continue;
            asked.insert(piece);
            if (!QFileInfo::exists(pieceFile(incoming, piece)))
                out.append(piece);
        }
    }
    return out;
}

bool keepPiece(const QString& incoming, const QByteArray& hash, QByteArrayView bytes)
{
    if (hash.size() != kMark || bytes.isEmpty() || bytes.size() > kPiece || sha256(bytes) != hash)
        return false;
    const QString path = pieceFile(incoming, hash);
    if (!QDir().mkpath(QFileInfo(path).path()))
        return false;
    // Whole or not there. Whether it reached the drive shows when the save is put together, where it is summed up again.
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes.data(), bytes.size()) == bytes.size() && file.commit();
}

std::expected<Kept, QString> putTogether(const QByteArray& listBytes, const QList<Kept>& have, const QString& incoming, const QString& saves, const Watch& watch)
{
    const auto list = readList(listBytes);
    if (!list)
        return std::unexpected(list.error());
    if (!QDir().mkpath(saves))
        return std::unexpected(tr("The folder for the world's copies can't be made."));
    const Twins twins(have);
    const PieceSource here(have);
    qint64 fresh = 0;
    for (const SavedFile& file : list->files) {
        if (twins.of(file).isEmpty())
            fresh += file.size;
    }
    QString why;
    if (!roomFor(saves, fresh, &why))
        return std::unexpected(why);
    const QString work = freshFolder(saves);
    auto cleanUp = qScopeGuard([&] { removeFolder(work); });
    const qint64 total = list->bytes();
    qint64 done = 0;
    for (const SavedFile& file : list->files) {
        const QString to = work + QStringLiteral("/world/") + file.path;
        if (!QDir().mkpath(QFileInfo(to).path()))
            return std::unexpected(tr("The folder for the world's copies can't be written to."));
        if (const QString twin = twins.of(file); !twin.isEmpty() && sameFile(twin, to)) {
            done += file.size;
            watch.say(done, total);
            continue;
        }
        QFile::remove(to);
        QFile out(to);
        if (!out.open(QIODevice::WriteOnly))
            return std::unexpected(tr("%1 could not be written: %2").arg(file.path, out.errorString()));
        for (const QByteArray& piece : file.pieces) {
            if (watch.stopped())
                return stopped();
            QByteArray bytes = here.read(piece);
            if (bytes.isEmpty()) {
                QFile arrived(pieceFile(incoming, piece));
                if (arrived.open(QIODevice::ReadOnly))
                    bytes = arrived.read(kPiece + 1);
                if (sha256(bytes) != piece) {
                    arrived.close();
                    // Asked for once more next time.
                    QFile::remove(arrived.fileName());
                    return std::unexpected(tr("A piece of %1 is missing.").arg(file.path));
                }
            }
            if (out.write(bytes) != bytes.size())
                return std::unexpected(tr("%1 could not be written: %2").arg(file.path, out.errorString()));
            done += bytes.size();
            watch.say(done, total);
        }
        out.close();
        if (QFileInfo(to).size() != file.size || !setModified(to, file.modified) || !flushFile(to))
            return std::unexpected(tr("The drive did not take %1.").arg(file.path));
    }
    Kept made;
    made.folder = work;
    made.list = *list;
    if (const QString wrong = verify(made, { watch.stop, {} }); !wrong.isEmpty())
        return watch.stopped() ? stopped() : std::expected<Kept, QString>(std::unexpected(wrong));
    return finish(work, saves, *list, listBytes);
}

QString bringTo(const Kept& save, const QString& played, bool trust, const Watch& watch)
{
    if (QFileInfo::exists(played) && WorldSpace::lockOf(played) == WorldSpace::Lock::Held)
        return tr("The world is still open in Minecraft.");
    if (!QDir().mkpath(played))
        return tr("The folder of the world can't be made.");
    const Walked there = walk(played);
    if (!there.link.isEmpty())
        return tr("%1 is a link to another place.").arg(there.link);
    QHash<QString, Entry> now;
    for (const Entry& file : there.files)
        now.insert(file.path, file);
    QList<const SavedFile*> fresh;
    qint64 total = 0;
    for (const SavedFile& file : save.list.files) {
        const auto it = now.constFind(file.path);
        if (trust && it != now.cend() && it->size == file.size && it->modified == file.modified)
            continue;
        fresh.append(&file);
        total += file.size;
    }
    QString why;
    if (!roomFor(played, total, &why))
        return why;
    QSet<QString> wanted;
    for (const SavedFile& file : save.list.files)
        wanted.insert(file.path);
    for (const Entry& file : there.files) {
        if (!wanted.contains(file.path) && !QFile::remove(played + QLatin1Char('/') + file.path))
            return tr("%1 can't be taken out of the world. Something has it open.").arg(file.path);
    }
    qint64 done = 0;
    for (const SavedFile* file : std::as_const(fresh)) {
        const QString to = played + QLatin1Char('/') + file->path;
        const QString part = to + QStringLiteral(".portal-part");
        if (!QDir().mkpath(QFileInfo(to).path()))
            return tr("The folder of the world can't be written to.");
        // Never a second name of the save's file: the game writes into this one.
        const auto pieces = copyCounted(save.world() + QLatin1Char('/') + file->path, part, file->size,
                                        [&](qint64 went) {
                                            done += went;
                                            watch.say(done, total);
                                            return !watch.stopped();
                                        },
                                        &why);
        if (!pieces || *pieces != file->pieces) {
            QFile::remove(part);
            if (watch.stopped())
                return tr("It was stopped.");
            return pieces ? tr("The copy of %1 on this PC is damaged.").arg(file->path) : tr("%1 could not be copied: %2").arg(file->path, why);
        }
        if (!setModified(part, file->modified) || !flushFile(part) || !StoreFiles::replace(part, to)) {
            QFile::remove(part);
            return tr("%1 can't be put into the world. Something has it open.").arg(file->path);
        }
    }
    return {};
}

}  // namespace WorldKeep
