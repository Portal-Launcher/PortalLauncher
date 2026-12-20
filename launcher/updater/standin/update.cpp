// SPDX-License-Identifier: GPL-3.0-only
// The stand-in behind portal/update.h, until libraries/portal-update lands. It serves the fake
// releases of a feed folder, which is all the lab and the tests need:
//
//   <feed>/releases.json                      [{ "version", "published", "notes", "prerelease" }]
//   <feed>/<version>/portal-files.json        { "version", "files": [{ "path", "size", "sha256" }] }
//   <feed>/<version>/files/<path>             the files themselves
//
// PORTAL_UPDATE_FEED names the folder, and PORTAL_UPDATE_FEED_SPEED how many bytes a second a
// fetch may take (8 MB by default), so a picture can catch one half way.

#include "portal/update.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QUrl>

#include <algorithm>
#include <chrono>
#include <thread>

namespace portal::update {

namespace {

QString qs(const std::filesystem::path& path)
{
    return QString::fromStdU16String(path.u16string());
}

std::string utf8(const QString& text)
{
    return text.toStdString();
}

Error error(const char* code, const QString& message, bool retry = false)
{
    return Error{ code, utf8(message), retry };
}

QString feed()
{
    return qEnvironmentVariable("PORTAL_UPDATE_FEED");
}

qint64 speed()
{
    bool ok = false;
    const qint64 wanted = qEnvironmentVariable("PORTAL_UPDATE_FEED_SPEED").toLongLong(&ok);
    return ok && wanted > 0 ? wanted : 8LL * 1024 * 1024;
}

// The same rules as parseUpdateManifest: nothing in a manifest reaches outside the folder.
bool safe(const QString& path)
{
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1Char('\\')) || path.contains(QStringLiteral("..")))
        return false;
    if (path.size() > 1 && path.at(1) == QLatin1Char(':'))
        return false;
    return !QDir::isAbsolutePath(path);
}

QByteArray sha256Of(const QString& file)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&in);
    return hash.result().toHex();
}

struct Entry {
    QString path;
    qint64 size = 0;
    QByteArray sha256;
};

struct Manifest {
    QString version;
    QList<Entry> files;
};

std::expected<Manifest, Error> readManifest(const QString& file)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly))
        return std::unexpected(error("manifest-missing", QStringLiteral("The release has no list of files."), true));
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    Manifest manifest;
    manifest.version = root.value(QStringLiteral("version")).toString();
    for (const QJsonValue& value : root.value(QStringLiteral("files")).toArray()) {
        const QJsonObject file = value.toObject();
        Entry entry{ file.value(QStringLiteral("path")).toString(), file.value(QStringLiteral("size")).toInteger(),
                     file.value(QStringLiteral("sha256")).toString().toLatin1().toLower() };
        if (!safe(entry.path))
            return std::unexpected(error("manifest-unsafe", QStringLiteral("The list of files names a place outside the install folder.")));
        manifest.files.append(entry);
    }
    if (manifest.version.isEmpty())
        return std::unexpected(error("manifest-broken", QStringLiteral("The list of files could not be read.")));
    return manifest;
}

QString manifestFile(const QString& version)
{
    return QDir(feed()).filePath(version + QStringLiteral("/portal-files.json"));
}

// The files of `manifest` that differ from what is in `dir`.
QList<Entry> changed(const Manifest& manifest, const QString& dir)
{
    QList<Entry> out;
    for (const Entry& entry : manifest.files) {
        const QString there = QDir(dir).filePath(entry.path);
        const QFileInfo info(there);
        if (!info.isFile() || info.size() != entry.size || sha256Of(there) != entry.sha256)
            out.append(entry);
    }
    return out;
}

// Sleeps until `budget` bytes are allowed by the speed, a little at a time so a stop is heard.
bool pace(const QElapsedTimer& clock, qint64 sent, const std::stop_token& stop)
{
    const qint64 due = sent * 1000 / speed();
    while (clock.elapsed() < due) {
        if (stop.stop_requested())
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min<qint64>(40, due - clock.elapsed() + 1)));
    }
    return !stop.stop_requested();
}

}  // namespace

Engine::Engine(std::filesystem::path installDir) : m_installDir(std::move(installDir)) {}

std::expected<std::vector<Release>, Error> Engine::releases(bool prereleases)
{
    if (feed().isEmpty())
        return std::unexpected(error("no-feed", QStringLiteral("This build has no update engine yet."), false));
    QFile in(QDir(feed()).filePath(QStringLiteral("releases.json")));
    if (!in.open(QIODevice::ReadOnly))
        return std::unexpected(error("offline", QStringLiteral("The list of releases could not be reached."), true));
    std::vector<Release> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(in.readAll()).array()) {
        const QJsonObject release = value.toObject();
        Release r;
        r.version = utf8(release.value(QStringLiteral("version")).toString());
        r.published = utf8(release.value(QStringLiteral("published")).toString());
        r.notes = utf8(release.value(QStringLiteral("notes")).toString());
        r.prerelease = release.value(QStringLiteral("prerelease")).toBool();
        const QString manifest = manifestFile(QString::fromStdString(r.version));
        r.manifestUrl = utf8(QUrl::fromLocalFile(manifest).toString());
        r.manifestSha256 = sha256Of(manifest).toStdString();
        if (r.version.empty() || (r.prerelease && !prereleases))
            continue;
        out.push_back(std::move(r));
    }
    return out;
}

std::expected<Plan, Error> Engine::plan(const Release& to, bool repair)
{
    const auto manifest = readManifest(manifestFile(QString::fromStdString(to.version)));
    if (!manifest)
        return std::unexpected(manifest.error());
    Plan plan;
    plan.to = to.version;
    plan.repair = repair;
    QFile installed(QDir(qs(m_installDir)).filePath(QStringLiteral("portal-install.json")));
    if (installed.open(QIODevice::ReadOnly))
        plan.from = utf8(QJsonDocument::fromJson(installed.readAll()).object().value(QStringLiteral("version")).toString());
    const QList<Entry> fetch = changed(*manifest, qs(m_installDir));
    for (const Entry& entry : manifest->files)
        plan.installBytes += static_cast<uint64_t>(entry.size);
    for (const Entry& entry : fetch)
        plan.downloadBytes += static_cast<uint64_t>(entry.size);
    plan.fetch = static_cast<int>(fetch.size());
    plan.keep = static_cast<int>(manifest->files.size() - fetch.size());
    return plan;
}

std::expected<void, Error> Engine::stage(const Plan& plan,
                                         const std::filesystem::path& staging,
                                         std::function<void(const Progress&)> progress,
                                         std::stop_token stop)
{
    const QString version = QString::fromStdString(plan.to);
    const auto manifest = readManifest(manifestFile(version));
    if (!manifest)
        return std::unexpected(manifest.error());
    const QDir into(qs(staging));
    if (!QDir().mkpath(into.path()))
        return std::unexpected(error("staging", QStringLiteral("The staging folder could not be made."), true));
    const QDir from(QDir(feed()).filePath(version + QStringLiteral("/files")));

    // What was already fetched and checked is kept: a stop picks up where it left off.
    const QList<Entry> fetch = changed(*manifest, qs(m_installDir));
    qint64 total = 0;
    for (const Entry& entry : fetch)
        total += entry.size;
    qint64 done = 0;
    QElapsedTimer clock;
    clock.start();
    qint64 sent = 0;
    const auto say = [&](Phase phase, const QString& file) {
        if (progress)
            progress(Progress{ phase, static_cast<uint64_t>(done), static_cast<uint64_t>(total),
                               clock.elapsed() > 0 ? sent * 1000.0 / static_cast<double>(clock.elapsed()) : 0.0, utf8(file) });
    };
    say(Phase::Resolving, {});
    for (const Entry& entry : fetch) {
        const QString target = into.filePath(entry.path);
        if (QFileInfo(target).size() == entry.size && sha256Of(target) == entry.sha256) {
            done += entry.size;
            continue;
        }
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile source(from.filePath(entry.path));
        if (!source.open(QIODevice::ReadOnly))
            return std::unexpected(error("fetch", QStringLiteral("%1 could not be fetched.").arg(entry.path), true));
        const QString part = target + QStringLiteral(".part");
        QFile out(part);
        if (!out.open(QIODevice::ReadWrite))
            return std::unexpected(error("staging", QStringLiteral("%1 could not be written.").arg(entry.path), true));
        // A part file from an earlier try is picked up where it stopped.
        const qint64 had = std::min(out.size(), entry.size);
        out.seek(had);
        source.seek(had);
        done += had;
        while (!source.atEnd()) {
            const QByteArray chunk = source.read(256 * 1024);
            if (chunk.isEmpty() || out.write(chunk) != chunk.size())
                return std::unexpected(error("staging", QStringLiteral("%1 could not be written.").arg(entry.path), true));
            done += chunk.size();
            sent += chunk.size();
            say(Phase::Downloading, entry.path);
            if (!pace(clock, sent, stop)) {
                out.close();
                return std::unexpected(error("cancelled", QStringLiteral("Stopped."), true));
            }
        }
        out.close();
        say(Phase::Verifying, entry.path);
        if (sha256Of(part) != entry.sha256) {
            QFile::remove(part);
            return std::unexpected(error("checksum", QStringLiteral("%1 did not match the release.").arg(entry.path), true));
        }
        QFile::remove(target);
        if (!QFile::rename(part, target))
            return std::unexpected(error("staging", QStringLiteral("%1 could not be put in place.").arg(entry.path), true));
    }
    QFile::remove(into.filePath(QStringLiteral("portal-files.json")));
    QFile::copy(manifestFile(version), into.filePath(QStringLiteral("portal-files.json")));
    say(Phase::Done, {});
    return {};
}

std::expected<void, Error> Engine::apply(const std::filesystem::path&, std::function<void(const Progress&)>)
{
    return std::unexpected(error("unsupported", QStringLiteral("Only the installer applies an update.")));
}

}  // namespace portal::update
