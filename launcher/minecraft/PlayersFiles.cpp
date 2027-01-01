// SPDX-License-Identifier: GPL-3.0-only
#include "PlayersFiles.h"

#include <QCborMap>
#include <QCborValue>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <optional>

#include "FileSystem.h"
#include "KeptFile.h"
#include "SettingsMerge.h"

namespace PlayersFiles {

const char* const OldFolder = "old-settings";

namespace {

const QString ListFile = QStringLiteral("pack-files.json");
const QString CopiesFile = QStringLiteral("pack-settings.dat");
const QString Off = QStringLiteral(".disabled");
// Settings are small. What is bigger is content, and that is the pack's.
constexpr qint64 Biggest = 4 * 1024 * 1024;

// A settings file, by where it is and what it is called.
bool isSettings(const QString& path, qint64 size)
{
    static const QStringList s_content{ QStringLiteral("jar"),  QStringLiteral("zip"),  QStringLiteral("disabled"), QStringLiteral("png"), QStringLiteral("ogg"),
                                        QStringLiteral("nbt"),  QStringLiteral("mca"),  QStringLiteral("class"),    QStringLiteral("dll"), QStringLiteral("so"),
                                        QStringLiteral("ttf"),  QStringLiteral("mrpack") };
    return size <= Biggest && !path.startsWith(QLatin1String("saves/"), Qt::CaseInsensitive) &&
           !path.startsWith(QLatin1String("mods/.index/"), Qt::CaseInsensitive) && !s_content.contains(QFileInfo(path).suffix().toLower());
}

// Empty when it cannot be read, which is never the same as another file.
QByteArray sumOf(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    return hash.addData(&file) ? hash.result().toHex() : QByteArray();
}

QStringList filesUnder(const QString& folder)
{
    QStringList files;
    const QDir base(folder);
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        files.append(base.relativeFilePath(it.next()));
    return files;
}

QHash<QString, QByteArray> recorded(const QString& root)
{
    QHash<QString, QByteArray> sums;
    KeptFile::State state{};
    const auto bytes = KeptFile::bytesOf(QDir(root).filePath(ListFile), &state);
    if (!bytes)
        return sums;
    const QJsonObject files = QJsonDocument::fromJson(*bytes).object().value(QLatin1String("files")).toObject();
    for (auto it = files.constBegin(); it != files.constEnd(); ++it)
        sums.insert(it.key(), it.value().toString().toLatin1());
    return sums;
}

void writeList(const QString& root, const QJsonObject& files)
{
    const QJsonDocument doc(QJsonObject{ { QStringLiteral("formatVersion"), 1 }, { QStringLiteral("files"), files } });
    if (const QString why = KeptFile::save(QDir(root).filePath(ListFile), doc.toJson(QJsonDocument::Compact)); !why.isEmpty())
        qWarning() << "What the pack in" << root << "brings could not be written down:" << why;
}

// The pack's settings themselves. They shrink to next to nothing, and without them nobody can say which value in a file
// is the player's.
void writeCopies(const QString& root, const QCborMap& copies)
{
    if (const QString why = KeptFile::save(QDir(root).filePath(CopiesFile), qCompress(copies.toCborValue().toCbor())); !why.isEmpty())
        qWarning() << "The settings the pack in" << root << "brings could not be copied:" << why;
}

QCborMap copied(const QString& root)
{
    KeptFile::State state{};
    const auto bytes = KeptFile::bytesOf(QDir(root).filePath(CopiesFile), &state);
    return bytes && !bytes->isEmpty() ? QCborValue::fromCbor(qUncompress(*bytes)).toMap() : QCborMap();
}

QByteArray contentsOf(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString keyOf(const QByteArray& line)
{
    return QString::fromLatin1(line.left(line.indexOf(':')).trimmed());
}

}  // namespace

QByteArray mergedOptions(const QByteArray& players, const QByteArray& packs)
{
    QSet<QString> known;
    for (const QByteArray& line : players.split('\n'))
        known.insert(keyOf(line));
    const QByteArray end = players.contains("\r\n") ? "\r\n" : "\n";
    QByteArray merged = players;
    for (QByteArray line : packs.split('\n')) {
        if (line.endsWith('\r'))
            line.chop(1);
        // `version` says which game wrote the file. Taken from the pack it would make the game read the player's lines wrongly.
        const QString key = keyOf(line);
        if (!line.contains(':') || key.isEmpty() || key == QLatin1String("version") || known.contains(key))
            continue;
        if (!merged.isEmpty() && !merged.endsWith('\n'))
            merged += end;
        merged += line + end;
    }
    return merged;
}

void record(const QString& root, const QString& game)
{
    const QDir folder(QDir(root).filePath(game));
    QJsonObject files;
    QCborMap copies;
    for (const QString& path : filesUnder(folder.path())) {
        const QString full = folder.filePath(path);
        const qint64 size = QFileInfo(full).size();
        if (!isSettings(path, size))
            continue;
        if (const QByteArray sum = sumOf(full); !sum.isEmpty())
            files.insert(path, QString::fromLatin1(sum));
        if (SettingsMerge::reads(path, size))
            copies.insert(path, contentsOf(full));
    }
    writeList(root, files);
    writeCopies(root, copies);
}

bool counts(const QString& path, qint64 size)
{
    return isSettings(path, size);
}

void recordLate(const QString& root, const QHash<QString, QByteArray>& contents)
{
    if (QFileInfo::exists(QDir(root).filePath(ListFile)))
        return;
    QJsonObject files;
    QCborMap copies;
    for (auto it = contents.constBegin(); it != contents.constEnd(); ++it) {
        if (isSettings(it.key(), it.value().size()))
            files.insert(it.key(), QString::fromLatin1(QCryptographicHash::hash(it.value(), QCryptographicHash::Sha1).toHex()));
        if (SettingsMerge::reads(it.key(), it.value().size()))
            copies.insert(it.key(), it.value());
    }
    writeList(root, files);
    writeCopies(root, copies);
}

std::optional<QString> keep(const QString& live, const QStringList& paths)
{
    const QDir root(live);
    const QString named = QLatin1String(OldFolder) + QLatin1Char('/') + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm"));
    QString folder = named;
    for (int i = 2; root.exists(folder); i++)
        folder = QStringLiteral("%1 (%2)").arg(named).arg(i);
    const QDir to(root.filePath(folder));
    for (const QString& path : paths) {
        QFile file(root.filePath(path));
        if (!QDir().mkpath(QFileInfo(to.filePath(path)).absolutePath()) || !file.copy(to.filePath(path))) {
            qWarning() << path << "could not be kept:" << file.errorString();
            QDir(to).removeRecursively();
            return {};
        }
    }
    return to.path();
}

Decision decide(const QString& live, const QString& staged, const QString& game, const QStringList& gone)
{
    static const QStringList s_players{ QStringLiteral("optionsof.txt"), QStringLiteral("optionsshaders.txt"), QStringLiteral("servers.dat") };
    Decision decision;
    const QDir liveGame(QDir(live).filePath(game));
    const QDir stagedGame(QDir(staged).filePath(game));
    const QString prefix = game + QLatin1Char('/');
    const QHash<QString, QByteArray> brought = recorded(live);
    // Only read when there is a file that both have changed.
    std::optional<QCborMap> copies;

    const QStringList incoming = filesUnder(stagedGame.path());
    QSet<QString> comes(incoming.begin(), incoming.end());
    QStringList paths = incoming;
    for (const QString& path : gone) {
        const QString clean = QDir::cleanPath(path);
        if (clean.startsWith(prefix) && !comes.contains(clean.mid(prefix.size())))
            paths.append(clean.mid(prefix.size()));
    }
    paths.removeDuplicates();

    for (const QString& path : std::as_const(paths)) {
        const QFileInfo here(liveGame.filePath(path));
        const bool arrives = comes.contains(path);

        // The same mod, switched off here: it arrives switched off.
        if (arrives && !path.endsWith(Off, Qt::CaseInsensitive) && !here.exists() && QFileInfo::exists(here.filePath() + Off) &&
            path.startsWith(QLatin1String("mods/"), Qt::CaseInsensitive)) {
            const QString from = stagedGame.filePath(path);
            if (!QFileInfo::exists(from + Off) && !QFile::rename(from, from + Off))
                qWarning() << path << "is switched off here and could not be set to arrive so.";
            continue;
        }
        if (!here.isFile())
            continue;
        if (path.compare(QLatin1String("options.txt"), Qt::CaseInsensitive) == 0) {
            QFile mine(here.filePath());
            QFile theirs(stagedGame.filePath(path));
            bool merged = false;
            if (arrives && mine.open(QIODevice::ReadOnly) && theirs.open(QIODevice::ReadOnly)) {
                const QByteArray bytes = mergedOptions(mine.readAll(), theirs.readAll());
                theirs.close();
                merged = KeptFile::save(theirs.fileName(), bytes).isEmpty();
            }
            if (!merged)
                decision.stays.insert(prefix + path);
            continue;
        }
        if (s_players.contains(path, Qt::CaseInsensitive)) {
            decision.stays.insert(prefix + path);
            continue;
        }
        if (!isSettings(path, here.size()))
            continue;
        const QByteArray mine = sumOf(here.filePath());
        const QByteArray theirs = arrives ? sumOf(stagedGame.filePath(path)) : QByteArray();
        if (!mine.isEmpty() && mine == theirs)
            continue;
        const QByteArray before = brought.value(path);
        if (!before.isEmpty() && mine == before)
            continue;  // as the pack brought it
        if (arrives && !before.isEmpty() && theirs == before) {
            decision.stays.insert(prefix + path);
            continue;
        }
        if (arrives && !before.isEmpty() && !mine.isEmpty() && SettingsMerge::reads(path, here.size())) {
            if (!copies)
                copies = copied(live);
            const QByteArray packs = copies->value(path).toByteArray();
            if (QCryptographicHash::hash(packs, QCryptographicHash::Sha1).toHex() == before) {
                const QString to = stagedGame.filePath(path);
                const QByteArray fresh = contentsOf(to);
                const auto merged = SettingsMerge::merge(path, packs, contentsOf(here.filePath()), fresh);
                if (merged && (merged->text == fresh || KeptFile::save(to, merged->text).isEmpty()) && merged->whole)
                    continue;
            }
        }
        decision.keepOld.append(prefix + path);
    }
    return decision;
}

}  // namespace PlayersFiles
