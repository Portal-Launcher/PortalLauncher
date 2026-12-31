// SPDX-License-Identifier: GPL-3.0-only
#include "ArchiveSources.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostAddress>
#include <QJsonDocument>
#include <QSet>
#include <QUrl>

#include <optional>

#include "FileSystem.h"
#include "KeptFile.h"
#include "SafeNames.h"
#include "modplatform/helpers/HashUtils.h"
#include "modplatform/packwiz/Packwiz.h"

namespace PortalSettings {

namespace {

const QString kOff = QStringLiteral(".disabled");
const QString kModrinth = QStringLiteral("modrinth");
const QString kCurseforge = QStringLiteral("curseforge");

// The hash is what a file is held against in the end, but nobody on the way needs to see what is fetched.
bool isUsable(const QString& address)
{
    const QUrl url(address);
    if (!url.isValid() || url.host().isEmpty())
        return false;
    // The stand-in for the sites in a scripted run is on this PC.
    return url.scheme() == QLatin1String("https") ||
           (url.scheme() == QLatin1String("http") && (url.host() == QLatin1String("localhost") || QHostAddress(url.host()).isLoopback()));
}

struct Hashes {
    QString sha1;
    QString sha512;
};

std::optional<Hashes> hashesOf(const QString& path, const std::atomic_bool* cancel)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash sha1(QCryptographicHash::Sha1);
    QCryptographicHash sha512(QCryptographicHash::Sha512);
    QByteArray piece(1024 * 1024, Qt::Uninitialized);
    for (;;) {
        if (cancel && cancel->load())
            return {};
        const qint64 got = file.read(piece.data(), piece.size());
        if (got < 0)
            return {};
        if (got == 0)
            break;
        const QByteArrayView read(piece.constData(), got);
        sha1.addData(read);
        sha512.addData(read);
    }
    return Hashes{ QString::fromLatin1(sha1.result().toHex()), QString::fromLatin1(sha512.result().toHex()) };
}

void addUrl(ElsewhereFile& file, const QString& url)
{
    if (isUsable(url) && !file.urls.contains(url))
        file.urls.append(url);
}

}  // namespace

QString ElsewhereFile::title() const
{
    if (!name.isEmpty())
        return name;
    QString file = path.section(QLatin1Char('/'), -1);
    if (file.endsWith(kOff))
        file.chop(kOff.size());
    return file;
}

QJsonObject ElsewhereFile::toJson() const
{
    QJsonObject json{ { "path", path },
                      { "size", static_cast<double>(size) },
                      { "sha1", sha1 },
                      { "sha512", sha512 },
                      { "name", name },
                      { "source", source },
                      { "project", project },
                      { "version", version },
                      { "disabled", disabled() },
                      { "urls", QJsonArray::fromStringList(urls) } };
    if (!index.isEmpty())
        json.insert("index", index);
    if (!indexText.isEmpty())
        json.insert("indexText", indexText);
    return json;
}

ElsewhereFile ElsewhereFile::fromJson(const QJsonObject& json)
{
    ElsewhereFile file;
    file.path = json.value("path").toString();
    file.size = static_cast<qint64>(json.value("size").toDouble());
    file.sha1 = json.value("sha1").toString().toLower();
    file.sha512 = json.value("sha512").toString().toLower();
    file.name = json.value("name").toString();
    file.source = json.value("source").toString();
    file.project = json.value("project").toString();
    file.version = json.value("version").toString();
    for (const QJsonValue& url : json.value("urls").toArray())
        addUrl(file, url.toString());
    file.index = json.value("index").toString();
    file.indexText = json.value("indexText").toString();
    if (!SafeNames::isPlainPath(file.index))
        file.index.clear();
    if (!SafeNames::isPlainPath(file.path) || file.sha1.size() != 40 || file.size <= 0)
        file.path.clear();
    return file;
}

QJsonArray toJson(const QList<ElsewhereFile>& files)
{
    QJsonArray list;
    for (const ElsewhereFile& file : files)
        list.append(file.toJson());
    return list;
}

QList<ElsewhereFile> filesFromJson(const QJsonArray& json)
{
    QList<ElsewhereFile> files;
    for (const QJsonValue& one : json) {
        if (ElsewhereFile file = ElsewhereFile::fromJson(one.toObject()); !file.path.isEmpty())
            files.append(file);
    }
    return files;
}

QList<ElsewhereFile> filesFromSites(const QString& instanceRoot, const std::atomic_bool* cancel)
{
    QList<ElsewhereFile> found;
    QSet<QString> taken;
    const QDir root(instanceRoot);
    for (const QString& game : { QStringLiteral("minecraft"), QStringLiteral(".minecraft") }) {
        for (const QString& kind : { QStringLiteral("mods"), QStringLiteral("resourcepacks"), QStringLiteral("shaderpacks") }) {
            const QDir folder(root.filePath(game + QLatin1Char('/') + kind));
            const QDir index(folder.filePath(QStringLiteral(".index")));
            for (const QString& entry : index.entryList({ QStringLiteral("*.pw.toml") }, QDir::Files | QDir::Hidden)) {
                if (cancel && cancel->load())
                    return {};
                const auto meta = Packwiz::V1::getIndexForMod(index, entry);
                if (!SafeNames::isPlain(meta.filename) || meta.hash.isEmpty())
                    continue;
                QFileInfo file(folder.filePath(meta.filename));
                if (!file.isFile())
                    file.setFile(folder.filePath(meta.filename + kOff));
                if (!file.isFile() || file.isSymLink() || file.size() <= LeastElsewhere)
                    continue;
                ElsewhereFile out;
                out.path = root.relativeFilePath(file.absoluteFilePath());
                // Two entries for one file.
                if (taken.contains(out.path))
                    continue;
                out.size = file.size();
                out.modifiedMs = file.lastModified().toMSecsSinceEpoch();
                const auto hashes = hashesOf(file.absoluteFilePath(), cancel);
                if (!hashes)
                    continue;
                out.sha1 = hashes->sha1;
                out.sha512 = hashes->sha512;
                // Whoever changed a file changed it on purpose, and no site has that one.
                const auto kindOfHash = Hashing::algorithmFromString(meta.hashFormat);
                QString now;
                if (kindOfHash == Hashing::Algorithm::Sha1)
                    now = out.sha1;
                else if (kindOfHash == Hashing::Algorithm::Sha512)
                    now = out.sha512;
                else if (kindOfHash != Hashing::Algorithm::Unknown)
                    now = Hashing::hash(file.absoluteFilePath(), kindOfHash);
                if (now.isEmpty() || now.compare(meta.hash, Qt::CaseInsensitive) != 0)
                    continue;
                out.name = meta.name;
                out.source = meta.provider == ModPlatform::ResourceProvider::MODRINTH ? kModrinth : kCurseforge;
                out.project = meta.projectId.toString();
                out.version = meta.fileId.toString();
                out.index = root.relativeFilePath(index.filePath(entry));
                taken.insert(out.path);
                found.append(out);
            }
        }
    }
    return found;
}

QByteArray modrinthQuestion(const QList<ElsewhereFile>& files)
{
    // CurseForge's files too: many are on both, and then there are two places to have them from.
    QJsonArray hashes;
    for (const ElsewhereFile& file : files)
        hashes.append(file.sha1);
    if (hashes.isEmpty())
        return {};
    return QJsonDocument(QJsonObject{ { "hashes", hashes }, { "algorithm", "sha1" } }).toJson(QJsonDocument::Compact);
}

QByteArray curseforgeQuestion(const QList<ElsewhereFile>& files)
{
    QJsonArray ids;
    for (const ElsewhereFile& file : files) {
        if (file.source == kCurseforge && file.version.toLongLong() > 0)
            ids.append(static_cast<double>(file.version.toLongLong()));
    }
    if (ids.isEmpty())
        return {};
    return QJsonDocument(QJsonObject{ { "fileIds", ids } }).toJson(QJsonDocument::Compact);
}

void takeModrinthAnswer(QList<ElsewhereFile>& files, const QByteArray& answer)
{
    const QJsonObject versions = QJsonDocument::fromJson(answer).object();
    for (ElsewhereFile& file : files) {
        for (const QJsonValue& one : versions.value(file.sha1).toObject().value("files").toArray()) {
            const QJsonObject theirs = one.toObject();
            if (theirs.value("hashes").toObject().value("sha1").toString().compare(file.sha1, Qt::CaseInsensitive) == 0 &&
                static_cast<qint64>(theirs.value("size").toDouble()) == file.size)
                addUrl(file, theirs.value("url").toString());
        }
    }
}

void takeCurseforgeAnswer(QList<ElsewhereFile>& files, const QByteArray& answer)
{
    QHash<QString, QJsonObject> byId;
    for (const QJsonValue& one : QJsonDocument::fromJson(answer).object().value("data").toArray())
        byId.insert(QString::number(static_cast<qint64>(one.toObject().value("id").toDouble())), one.toObject());
    for (ElsewhereFile& file : files) {
        const QJsonObject theirs = file.source == kCurseforge ? byId.value(file.version) : QJsonObject();
        // No address: the author wants it downloaded on the site's own pages, and Portal cannot fetch it.
        const QString url = theirs.value("downloadUrl").toString();
        if (url.isEmpty() || !theirs.value("isAvailable").toBool(true) || static_cast<qint64>(theirs.value("fileLength").toDouble()) != file.size)
            continue;
        for (const QJsonValue& hash : theirs.value("hashes").toArray()) {
            // 1 is SHA-1 with them.
            if (hash.toObject().value("algo").toInt() == 1 && hash.toObject().value("value").toString().compare(file.sha1, Qt::CaseInsensitive) == 0)
                addUrl(file, url);
        }
    }
}

QList<ElsewhereFile> confirmed(const QList<ElsewhereFile>& files)
{
    QList<ElsewhereFile> have;
    for (const ElsewhereFile& file : files) {
        if (!file.urls.isEmpty())
            have.append(file);
    }
    return have;
}

bool unchanged(const QString& instanceRoot, const ElsewhereFile& file)
{
    const QFileInfo now(QDir(instanceRoot).filePath(file.path));
    return now.isFile() && now.size() == file.size && now.lastModified().toMSecsSinceEpoch() == file.modifiedMs;
}

namespace MissingFiles {

QString fileName()
{
    return QStringLiteral("portal-missing.json");
}

bool isThere(const QString& instanceRoot, const ElsewhereFile& file)
{
    const QDir root(instanceRoot);
    const QString other = file.disabled() ? file.path.chopped(kOff.size()) : file.path + kOff;
    return QFileInfo(root.filePath(file.path)).isFile() || QFileInfo(root.filePath(other)).isFile();
}

QList<ElsewhereFile> read(const QString& instanceRoot)
{
    QFile file(QDir(instanceRoot).filePath(fileName()));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QList<ElsewhereFile> missing;
    for (const ElsewhereFile& one : filesFromJson(QJsonDocument::fromJson(file.readAll()).object().value("files").toArray())) {
        if (!isThere(instanceRoot, one))
            missing.append(one);
    }
    return missing;
}

QString write(const QString& instanceRoot, const QList<ElsewhereFile>& files)
{
    const QString path = QDir(instanceRoot).filePath(fileName());
    if (files.isEmpty()) {
        QFile old(path);
        return !old.exists() || old.remove() ? QString() : old.errorString();
    }
    return KeptFile::save(path, QJsonDocument(QJsonObject{ { "version", 1 }, { "files", toJson(files) } }).toJson(QJsonDocument::Indented));
}

void giveIndexBack(const QString& instanceRoot, const ElsewhereFile& file)
{
    const QString path = QDir(instanceRoot).filePath(file.index);
    if (file.index.isEmpty() || file.indexText.isEmpty() || QFileInfo::exists(path) || !FS::ensureFilePathExists(path))
        return;
    KeptFile::save(path, file.indexText.toUtf8());
}

}  // namespace MissingFiles

}  // namespace PortalSettings
