// SPDX-License-Identifier: GPL-3.0-only
// The stand-in behind portal/update.h, until libraries/portal-update lands. It serves the fake
// releases of a feed folder, which is all the lab and the tests need:
//
//   <feed>/releases.json                      [{ "version", "published", "notes", "prerelease" }]
//   <feed>/<version>/portal-files.json        { "version", "files": [{ "path", "size", "sha256" }] }
//   <feed>/<version>/files/<path>             the files themselves
//
// A staging folder is laid out the way the real engine lays it out (libraries/portal-update/README.md):
// stage.json, and files/<path> for every fetched file.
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
#include <memory>
#include <optional>
#include <system_error>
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

Error error(std::string_view code, const QString& message, bool retry = false)
{
    return Error{ std::string(code), utf8(message), retry, {} };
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

std::expected<Manifest, Error> readManifest(const QString& where)
{
    QFile in(where);
    if (!in.open(QIODevice::ReadOnly))
        return std::unexpected(error(codes::releaseNotFound, QStringLiteral("The release has no list of files."), true));
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    Manifest manifest;
    manifest.version = root.value(QStringLiteral("version")).toString();
    for (const QJsonValue& value : root.value(QStringLiteral("files")).toArray()) {
        const QJsonObject file = value.toObject();
        Entry entry{ file.value(QStringLiteral("path")).toString(), file.value(QStringLiteral("size")).toInteger(),
                     file.value(QStringLiteral("sha256")).toString().toLatin1().toLower() };
        if (!safe(entry.path))
            return std::unexpected(
                error(codes::manifestUnsafe, QStringLiteral("The list of files names a place outside the install folder.")));
        manifest.files.append(entry);
    }
    if (manifest.version.isEmpty())
        return std::unexpected(error(codes::manifestBad, QStringLiteral("The list of files could not be read.")));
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

QString stageFile(const std::filesystem::path& staging)
{
    return QDir(qs(staging)).filePath(QStringLiteral("stage.json"));
}

void writeStage(const std::filesystem::path& staging, const Plan& plan, bool complete, qint64 done)
{
    const QJsonObject stage{ { QStringLiteral("from"), QString::fromStdString(plan.from) },
                             { QStringLiteral("to"), QString::fromStdString(plan.to) },
                             { QStringLiteral("complete"), complete },
                             { QStringLiteral("doneBytes"), done },
                             { QStringLiteral("downloadBytes"), static_cast<qint64>(plan.downloadBytes) } };
    QFile out(stageFile(staging));
    if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        out.write(QJsonDocument(stage).toJson());
}

}  // namespace

namespace detail {
struct PlanData {
    QList<Entry> fetch;
};
}  // namespace detail

std::string_view engineVersion() noexcept
{
    return "standin";
}

bool Plan::nothingToDo() const noexcept
{
    return fetch == 0 && remove == 0 && from == to;
}

std::string_view phaseName(Phase phase) noexcept
{
    switch (phase) {
        case Phase::Resolving:
            return "resolving";
        case Phase::Scanning:
            return "scanning";
        case Phase::Downloading:
            return "downloading";
        case Phase::Verifying:
            return "verifying";
        case Phase::Waiting:
            return "waiting";
        case Phase::Applying:
            return "applying";
        case Phase::Done:
            return "done";
    }
    return "done";
}

struct Engine::Impl {
    std::filesystem::path installDir;
    Options options;
};

Engine::Engine(std::filesystem::path installDir, Options options)
    : m_impl(std::make_unique<Impl>(Impl{ std::move(installDir), std::move(options) }))
{}
Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

const std::filesystem::path& Engine::installDir() const noexcept
{
    return m_impl->installDir;
}

std::expected<std::vector<Release>, Error> Engine::releases(bool prereleases)
{
    if (feed().isEmpty())
        return std::unexpected(error(codes::releasesUnavailable, QStringLiteral("This build has no update engine yet."), false));
    QFile in(QDir(feed()).filePath(QStringLiteral("releases.json")));
    if (!in.open(QIODevice::ReadOnly))
        return std::unexpected(error(codes::offline, QStringLiteral("The list of releases could not be reached."), true));
    std::vector<Release> out;
    for (const QJsonValue& value : QJsonDocument::fromJson(in.readAll()).array()) {
        const QJsonObject release = value.toObject();
        Release r;
        r.version = utf8(release.value(QStringLiteral("version")).toString());
        r.published = utf8(release.value(QStringLiteral("published")).toString());
        r.notes = utf8(release.value(QStringLiteral("notes")).toString());
        r.page = utf8(release.value(QStringLiteral("page")).toString());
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

std::expected<std::optional<Installed>, Error> Engine::installed() const
{
    QFile in(QDir(qs(m_impl->installDir)).filePath(QStringLiteral("portal-install.json")));
    if (!in.open(QIODevice::ReadOnly))
        return std::optional<Installed>();
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    Installed out;
    out.version = utf8(root.value(QStringLiteral("version")).toString());
    out.channel = utf8(root.value(QStringLiteral("channel")).toString(QStringLiteral("stable")));
    out.by = utf8(root.value(QStringLiteral("by")).toString());
    return std::optional<Installed>(out);
}

bool Engine::running() const
{
    return false;
}

std::expected<Plan, Error> Engine::plan(const Release& to, bool repair, ProgressFn progress)
{
    if (progress)
        progress(Progress{ Phase::Resolving, 0, 0, 0, {} });
    const auto manifest = readManifest(manifestFile(QString::fromStdString(to.version)));
    if (!manifest)
        return std::unexpected(manifest.error());
    Plan plan;
    plan.to = to.version;
    plan.repair = repair;
    if (const auto was = installed(); was && *was)
        plan.from = (*was)->version;
    if (progress)
        progress(Progress{ Phase::Scanning, 0, 0, 0, {} });
    auto data = std::make_shared<detail::PlanData>();
    data->fetch = changed(*manifest, qs(m_impl->installDir));
    for (const Entry& entry : manifest->files)
        plan.installBytes += static_cast<uint64_t>(entry.size);
    for (const Entry& entry : data->fetch)
        plan.downloadBytes += static_cast<uint64_t>(entry.size);
    plan.needBytes = plan.downloadBytes;
    plan.fetch = static_cast<int>(data->fetch.size());
    plan.keep = static_cast<int>(manifest->files.size() - data->fetch.size());
    plan.data = std::move(data);
    return plan;
}

std::filesystem::path Engine::stagingFor(const Plan& plan) const
{
    return m_impl->installDir / ".portal-update" / plan.to;
}

std::expected<void, Error> Engine::stage(const Plan& plan, const std::filesystem::path& staging, ProgressFn progress, std::stop_token stop)
{
    const QString version = QString::fromStdString(plan.to);
    if (!plan.data)
        return std::unexpected(error(codes::internal, QStringLiteral("The plan has no files.")));
    const QDir root(qs(staging));
    const QDir into(root.filePath(QStringLiteral("files")));
    if (!QDir().mkpath(into.path()))
        return std::unexpected(error(codes::diskWrite, QStringLiteral("The staging folder could not be made."), true));
    const QDir from(QDir(feed()).filePath(version + QStringLiteral("/files")));

    // What was already fetched and checked is kept: a stop picks up where it left off.
    const QList<Entry>& fetch = plan.data->fetch;
    qint64 total = 0;
    for (const Entry& entry : fetch)
        total += entry.size;
    qint64 done = 0;
    QElapsedTimer clock;
    clock.start();
    qint64 sent = 0;
    qint64 lastSaid = -1000;
    const auto say = [&](Phase phase, const QString& file, bool always) {
        // At most twenty times a second, and always at a change of phase.
        if (!progress || (!always && clock.elapsed() - lastSaid < 50))
            return;
        lastSaid = clock.elapsed();
        progress(Progress{ phase, static_cast<uint64_t>(done), static_cast<uint64_t>(total),
                           clock.elapsed() > 0 ? static_cast<double>(sent) * 1000.0 / static_cast<double>(clock.elapsed()) : 0.0,
                           utf8(file) });
    };
    writeStage(staging, plan, false, 0);
    say(Phase::Downloading, {}, true);
    for (const Entry& entry : fetch) {
        const QString target = into.filePath(entry.path);
        if (QFileInfo(target).size() == entry.size && sha256Of(target) == entry.sha256) {
            done += entry.size;
            continue;
        }
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile source(from.filePath(entry.path));
        if (!source.open(QIODevice::ReadOnly))
            return std::unexpected(error(codes::httpStatus, QStringLiteral("%1 could not be fetched.").arg(entry.path), true));
        const QString part = target + QStringLiteral(".part");
        QFile out(part);
        if (!out.open(QIODevice::ReadWrite))
            return std::unexpected(error(codes::diskWrite, QStringLiteral("%1 could not be written.").arg(entry.path), true));
        // A part file from an earlier try is picked up where it stopped.
        const qint64 had = std::min(out.size(), entry.size);
        out.seek(had);
        source.seek(had);
        done += had;
        while (!source.atEnd()) {
            const QByteArray chunk = source.read(256 * 1024);
            if (chunk.isEmpty() || out.write(chunk) != chunk.size())
                return std::unexpected(error(codes::diskWrite, QStringLiteral("%1 could not be written.").arg(entry.path), true));
            done += chunk.size();
            sent += chunk.size();
            say(Phase::Downloading, entry.path, false);
            if (!pace(clock, sent, stop)) {
                out.close();
                writeStage(staging, plan, false, done);
                return std::unexpected(error(codes::cancelled, QStringLiteral("Stopped."), true));
            }
        }
        out.close();
        say(Phase::Verifying, entry.path, true);
        if (sha256Of(part) != entry.sha256) {
            QFile::remove(part);
            return std::unexpected(error(codes::corrupt, QStringLiteral("%1 did not match the release.").arg(entry.path), true));
        }
        QFile::remove(target);
        if (!QFile::rename(part, target))
            return std::unexpected(error(codes::diskWrite, QStringLiteral("%1 could not be put in place.").arg(entry.path), true));
        say(Phase::Downloading, entry.path, true);
    }
    QFile::remove(root.filePath(QStringLiteral("portal-files.json")));
    QFile::copy(manifestFile(version), root.filePath(QStringLiteral("portal-files.json")));
    writeStage(staging, plan, true, done);
    say(Phase::Done, {}, true);
    return {};
}

std::expected<Staged, Error> Engine::staged(const std::filesystem::path& staging) const
{
    QFile in(stageFile(staging));
    if (!in.open(QIODevice::ReadOnly))
        return std::unexpected(error(codes::stagingBad, QStringLiteral("Nothing is staged there.")));
    const QJsonObject stage = QJsonDocument::fromJson(in.readAll()).object();
    Staged out;
    out.from = utf8(stage.value(QStringLiteral("from")).toString());
    out.to = utf8(stage.value(QStringLiteral("to")).toString());
    out.complete = stage.value(QStringLiteral("complete")).toBool();
    out.doneBytes = static_cast<uint64_t>(stage.value(QStringLiteral("doneBytes")).toInteger());
    out.downloadBytes = static_cast<uint64_t>(stage.value(QStringLiteral("downloadBytes")).toInteger());
    return out;
}

std::expected<void, Error> Engine::apply(const std::filesystem::path&, ProgressFn, std::stop_token)
{
    return std::unexpected(error(codes::internal, QStringLiteral("Only the installer applies an update.")));
}

std::expected<void, Error> Engine::discard(const std::filesystem::path& staging)
{
    std::error_code failed;
    std::filesystem::remove_all(staging, failed);
    if (failed)
        return std::unexpected(error(codes::diskWrite, QStringLiteral("The staging folder could not be removed."), true));
    return {};
}

std::expected<void, Error> Engine::uninstall(ProgressFn, std::stop_token)
{
    return std::unexpected(error(codes::internal, QStringLiteral("Only the installer removes Portal.")));
}

}  // namespace portal::update
