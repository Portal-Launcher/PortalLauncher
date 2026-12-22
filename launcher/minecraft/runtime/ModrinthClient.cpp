// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/ModrinthClient.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSet>
#include <QTimer>

#include <chrono>
#include <algorithm>
#include <functional>
#include <utility>

namespace Runtime {

namespace {

/** Smaller than this is no zip: it has no room for the end record. */
constexpr qint64 SmallestZip = 22;
/**
 * How much of a jar's end the first request asks for. Far more than the end record and its comment that
 * readFromZip looks for first (64 KiB), so the index of a mod with a couple of thousand files is in it, and
 * as a build lays a jar's own files down after its classes, most often the small file that is wanted too.
 */
constexpr qint64 FirstLook = 256 * 1024;
/** First requests for jars that are out at the same time: the files come from a content network. */
constexpr int LooksAtOnce = 6;

qint64 firstLookFrom(qint64 size)
{
    return std::max<qint64>(0, size - FirstLook);
}

QByteArray jsonList(const QStringList& values)
{
    return QJsonDocument(QJsonArray::fromStringList(values)).toJson(QJsonDocument::Compact);
}

}  // namespace

ModrinthClient::ModrinthClient(const Config& config, QNetworkAccessManager* manager) : m_config(config), m_manager(manager) {}

ModrinthClient::~ModrinthClient() = default;

void ModrinthClient::waitFor(int milliseconds) const
{
    QElapsedTimer waited;
    waited.start();
    while (!stopped() && waited.elapsed() < milliseconds) {
        QEventLoop loop;
        QTimer::singleShot(std::chrono::milliseconds(std::max<qint64>(1, std::min<qint64>(100, milliseconds - waited.elapsed()))), &loop,
                           &QEventLoop::quit);
        loop.exec();
    }
}

void ModrinthClient::waitFor(QNetworkReply* reply) const
{
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer look;
    QObject::connect(&look, &QTimer::timeout, &loop, [this, reply, &loop] {
        if (stopped()) {
            reply->abort();
            loop.quit();
        }
    });
    look.start(100);
    loop.exec();
}

QNetworkAccessManager* ModrinthClient::manager()
{
    if (!m_manager) {
        m_ownManager = std::make_unique<QNetworkAccessManager>();
        m_manager = m_ownManager.get();
    }
    return m_manager;
}

QUrl ModrinthClient::projectUrl(const QString& idOrSlug) const
{
    return QUrl(m_config.baseUrl + QStringLiteral("/project/") + QString::fromLatin1(QUrl::toPercentEncoding(idOrSlug)));
}

QUrl ModrinthClient::versionsUrl(const QString& idOrSlug, const QStringList& loaders, const QString& gameVersion) const
{
    // the API wants JSON arrays inside the query string, percent encoded
    QString text = m_config.baseUrl + QStringLiteral("/project/") + QString::fromLatin1(QUrl::toPercentEncoding(idOrSlug)) +
                   QStringLiteral("/version?loaders=") +
                   QString::fromLatin1(QUrl::toPercentEncoding(QString::fromLatin1(jsonList(loaders)))) +
                   QStringLiteral("&game_versions=") +
                   QString::fromLatin1(QUrl::toPercentEncoding(QString::fromLatin1(jsonList(QStringList{ gameVersion }))));
    return QUrl::fromEncoded(text.toLatin1());
}

void ModrinthClient::pace()
{
    if (m_requestedBefore) {
        const qint64 waited = m_sinceLastRequest.elapsed();
        if (waited < m_config.minIntervalMs)
            waitFor(static_cast<int>(m_config.minIntervalMs - waited));
    }
    m_requestedBefore = true;
    m_sinceLastRequest.restart();
}

QString ModrinthClient::cachePath(const QUrl& url) const
{
    const QByteArray key = QCryptographicHash::hash(url.toEncoded(), QCryptographicHash::Sha1).toHex();
    return QDir(m_config.cacheDir).filePath(QString::fromLatin1(key) + QStringLiteral(".json"));
}

bool ModrinthClient::readCache(const QUrl& url, QByteArray& body, bool ofAnyAge) const
{
    if (m_config.cacheDir.isEmpty())
        return false;
    const QFileInfo info(cachePath(url));
    if (!info.exists())
        return false;
    if (!ofAnyAge && info.lastModified().secsTo(QDateTime::currentDateTime()) > m_config.cacheSeconds)
        return false;
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly))
        return false;
    body = file.readAll();
    return !body.isEmpty();
}

void ModrinthClient::writeCache(const QUrl& url, const QByteArray& body) const
{
    if (m_config.cacheDir.isEmpty())
        return;
    // a cache that cannot be written is just a cache that is not there
    QDir().mkpath(m_config.cacheDir);
    QSaveFile file(cachePath(url));
    if (file.open(QIODevice::WriteOnly) && file.write(body) == body.size())
        file.commit();
}

void ModrinthClient::forgetCache(const QUrl& url) const
{
    if (!m_config.cacheDir.isEmpty())
        QFile::remove(cachePath(url));
}

ModrinthClient::Response ModrinthClient::get(const QUrl& url)
{
    Response response;
    if (readCache(url, response.body)) {
        response.status = 200;
        response.fromCache = true;
        return response;
    }

    // Without an answer, what was said once is better than nothing: the files it names are looked for on disk first.
    auto lastKnown = [&] {
        if (readCache(url, response.body, true)) {
            response.status = 200;
            response.error.clear();
            response.fromCache = true;
        }
        return response;
    };
    if (pointless(url)) {
        response.error = QStringLiteral("no connection");
        return lastKnown();
    }

    for (int attempt = 0; attempt <= m_config.maxRetries; ++attempt) {
        pace();

        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, m_config.userAgent);
        request.setRawHeader("Accept", "application/json");
        request.setTransferTimeout(m_config.timeoutMs);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

        ++m_networkRequests;
        QNetworkReply* reply = manager()->get(request);
        waitFor(reply);

        response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        response.body = reply->readAll();
        response.error = response.status == 0 || response.status >= 400 ? reply->errorString() : QString();
        // seconds until the rate limit window resets, when the server says so
        const int resetSeconds = reply->rawHeader("X-Ratelimit-Reset").toInt();
        reply->deleteLater();

        if (response.status == 200) {
            writeCache(url, response.body);
            return response;
        }
        if (response.status == 404)
            return response;

        const bool worthRetrying = response.status == 429 || response.status >= 500 || response.status == 0;
        if (stopped() || !worthRetrying || attempt == m_config.maxRetries) {
            if (response.status != 0)
                return response;
            if (!stopped())
                m_silent.insert(url.host());
            return lastKnown();
        }
        // 429 says how long to wait; the rest back off a little more each time
        const int pause = response.status == 429 ? std::min(std::max(resetSeconds, 1) * 1000, m_config.maxRateLimitWaitMs)
                                                 : m_config.retryBackoffMs * (attempt + 1);
        waitFor(pause);
        if (stopped())
            return lastKnown();
    }
    return response;
}

Lookup<ModrinthProject> ModrinthClient::project(const QString& idOrSlug)
{
    const QUrl url = projectUrl(idOrSlug);
    Response response = get(url);
    // a cached answer that no longer reads is dropped and asked for again, so a damaged file cannot stick
    if (response.status == 200 && response.fromCache && !parseModrinthProject(response.body)) {
        forgetCache(url);
        response = get(url);
    }
    if (response.status == 404)
        return Lookup<ModrinthProject>::notFound(QStringLiteral("no Modrinth project \"%1\"").arg(idOrSlug));
    if (response.status != 200) {
        return Lookup<ModrinthProject>::failed(
            QStringLiteral("Modrinth did not answer for \"%1\" (%2 %3)").arg(idOrSlug).arg(response.status).arg(response.error));
    }
    const std::optional<ModrinthProject> project = parseModrinthProject(response.body);
    if (!project)
        return Lookup<ModrinthProject>::failed(QStringLiteral("Modrinth's answer for \"%1\" could not be read").arg(idOrSlug));
    return Lookup<ModrinthProject>::success(*project);
}

Lookup<QList<ModrinthVersion>> ModrinthClient::versions(const QString& idOrSlug, const QStringList& loaders, const QString& gameVersion)
{
    const QUrl url = versionsUrl(idOrSlug, loaders, gameVersion);
    Response response = get(url);
    if (response.status == 200 && response.fromCache && !parseModrinthVersions(response.body)) {
        forgetCache(url);
        response = get(url);
    }
    if (response.status == 404)
        return Lookup<QList<ModrinthVersion>>::notFound(QStringLiteral("no Modrinth project \"%1\"").arg(idOrSlug));
    if (response.status != 200) {
        return Lookup<QList<ModrinthVersion>>::failed(
            QStringLiteral("Modrinth did not answer for \"%1\" (%2 %3)").arg(idOrSlug).arg(response.status).arg(response.error));
    }
    const std::optional<QList<ModrinthVersion>> versions = parseModrinthVersions(response.body);
    if (!versions)
        return Lookup<QList<ModrinthVersion>>::failed(QStringLiteral("Modrinth's answer for \"%1\" could not be read").arg(idOrSlug));
    return Lookup<QList<ModrinthVersion>>::success(*versions);
}

QNetworkRequest ModrinthClient::rangeRequest(const QUrl& url, qint64 from, qint64 length) const
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, m_config.userAgent);
    request.setRawHeader("Range", "bytes=" + QByteArray::number(from) + "-" + QByteArray::number(from + length - 1));
    request.setRawHeader("Accept-Encoding", "identity");
    request.setTransferTimeout(m_config.timeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return request;
}

std::optional<QByteArray> ModrinthClient::getRange(const QUrl& url, qint64 from, qint64 length, QByteArray& whole)
{
    if (!whole.isEmpty())
        return whole.mid(from, length);
    if (pointless(url))
        return std::nullopt;
    int status = 0;
    for (int attempt = 0; attempt <= m_config.maxRetries; ++attempt) {
        // files come from a content network, not from the API, so there is no rate limit to pace for
        ++m_networkRequests;
        QNetworkReply* reply = manager()->get(rangeRequest(url, from, length));
        waitFor(reply);
        status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool complete = reply->error() == QNetworkReply::NoError;
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (complete && status == 206 && body.size() == length)
            return body;
        if (complete && status == 200) {
            whole = body;
            return whole.mid(from, length);
        }
        if (stopped() || (status >= 400 && status < 500 && status != 429))
            return std::nullopt;
        if (attempt < m_config.maxRetries)
            waitFor(m_config.retryBackoffMs * (attempt + 1));
    }
    if (status == 0)
        m_silent.insert(url.host());
    return std::nullopt;
}

std::optional<LoaderNeeds> ModrinthClient::knownNeeds(const ModrinthFile& file) const
{
    if (const auto here = m_lookedInto.constFind(file.url); here != m_lookedInto.constEnd())
        return *here;
    // named after the jar's hash, so this never goes out of date
    if (m_config.cacheDir.isEmpty() || file.sha1.isEmpty())
        return std::nullopt;
    QFile saved(QDir(m_config.cacheDir).filePath(QStringLiteral("needs-%1.json").arg(file.sha1)));
    if (!saved.open(QIODevice::ReadOnly))
        return std::nullopt;
    return LoaderNeeds::fromJson(saved.readAll());
}

void ModrinthClient::keepNeeds(const ModrinthFile& file, const LoaderNeeds& needs)
{
    m_lookedInto.insert(file.url, needs);
    if (m_config.cacheDir.isEmpty() || file.sha1.isEmpty())
        return;
    QDir().mkpath(m_config.cacheDir);
    const QByteArray json = needs.toJson();
    QSaveFile save(QDir(m_config.cacheDir).filePath(QStringLiteral("needs-%1.json").arg(file.sha1)));
    if (save.open(QIODevice::WriteOnly) && save.write(json) == json.size())
        save.commit();
}

std::optional<LoaderNeeds> ModrinthClient::lookInto(const ModrinthFile& file, const Piece& first)
{
    QByteArray whole = first.whole ? first.bytes : QByteArray();
    const QUrl url(file.url);
    // what lies in the piece that came is taken from it; only the rest is asked for
    const RangeReader read = [&](qint64 from, qint64 length) -> std::optional<QByteArray> {
        if (from >= first.from && length >= 0 && from + length <= first.from + first.bytes.size())
            return first.bytes.mid(from - first.from, length);
        return getRange(url, from, length, whole);
    };
    const std::optional<QMap<QString, QByteArray>> texts = readFromZip(read, file.size, LoaderNeeds::fileNames());
    if (!texts)
        return std::nullopt;
    LoaderNeeds needs;
    for (auto text = texts->cbegin(); text != texts->cend(); ++text)
        needs.add(text.key(), text.value());
    return needs;
}

Lookup<LoaderNeeds> ModrinthClient::declaredNeeds(const ModrinthFile& file)
{
    if (const std::optional<LoaderNeeds> known = knownNeeds(file))
        return Lookup<LoaderNeeds>::success(*known);

    // one request for the end of the jar, which holds its index and most often the file that is wanted
    Piece first;
    if (file.size >= SmallestZip) {
        first.from = firstLookFrom(file.size);
        QByteArray whole;
        const std::optional<QByteArray> end = getRange(QUrl(file.url), first.from, file.size - first.from, whole);
        if (!end)
            return Lookup<LoaderNeeds>::failed(QStringLiteral("Modrinth did not send %1").arg(file.fileName));
        if (whole.isEmpty()) {
            first.bytes = *end;
        } else {
            first.from = 0;
            first.bytes = whole;
            first.whole = true;
        }
    }
    const std::optional<LoaderNeeds> needs = lookInto(file, first);
    if (!needs)
        return Lookup<LoaderNeeds>::failed(QStringLiteral("Modrinth did not send %1").arg(file.fileName));
    keepNeeds(file, *needs);
    return Lookup<LoaderNeeds>::success(*needs);
}

void ModrinthClient::lookAhead(const QList<ModrinthFile>& files)
{
    struct Look {
        ModrinthFile file;
        qint64 from = 0;
        qint64 length = 0;
        Piece first;
        bool arrived = false;
    };
    QList<Look> looks;
    QSet<QString> asked;
    for (const ModrinthFile& file : files) {
        // a jar too small to be one is answered by declaredNeeds without asking anyone
        if (file.url.isEmpty() || file.size < SmallestZip || asked.contains(file.url) || knownNeeds(file) || pointless(QUrl(file.url)))
            continue;
        asked.insert(file.url);
        Look look;
        look.file = file;
        look.from = firstLookFrom(file.size);
        look.length = file.size - look.from;
        looks.append(look);
    }
    if (looks.isEmpty())
        return;

    // Each answer is kept with its own jar, so the order they come back in changes nothing.
    QEventLoop loop;
    qsizetype next = 0;
    int out = 0;
    QSet<QNetworkReply*> open;
    std::function<void()> sendMore;
    sendMore = [&] {
        while (out < LooksAtOnce && next < looks.size() && !stopped()) {
            const qsizetype at = next++;
            const Look& look = looks.at(at);
            ++out;
            ++m_networkRequests;
            QNetworkReply* reply = manager()->get(rangeRequest(QUrl(look.file.url), look.from, look.length));
            open.insert(reply);
            QObject::connect(reply, &QNetworkReply::finished, &loop, [&, reply, at] {
                open.remove(reply);
                Look& done = looks[at];
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const bool complete = reply->error() == QNetworkReply::NoError;
                const QByteArray body = reply->readAll();
                reply->deleteLater();
                if (complete && status == 206 && body.size() == done.length) {
                    done.first.from = done.from;
                    done.first.bytes = body;
                    done.arrived = true;
                } else if (complete && status == 200) {
                    done.first.from = 0;
                    done.first.bytes = body;
                    done.first.whole = true;
                    done.arrived = true;
                }
                --out;
                sendMore();
                if (out == 0)
                    loop.quit();
            });
        }
    };
    sendMore();
    if (out == 0)
        return;
    QTimer watch;
    QObject::connect(&watch, &QTimer::timeout, &loop, [&] {
        if (!stopped())
            return;
        // Each answers with finished, and the last of them ends the loop.
        const QSet<QNetworkReply*> all = open;
        for (QNetworkReply* reply : all)
            reply->abort();
        loop.quit();
    });
    watch.start(100);
    loop.exec();

    // Read in the order given. What lies outside the first piece of a big jar is asked for one after another,
    // as declaredNeeds would; a jar where that fails is left to declaredNeeds too.
    for (const Look& look : std::as_const(looks)) {
        if (!look.arrived)
            continue;
        if (const std::optional<LoaderNeeds> needs = lookInto(look.file, look.first))
            keepNeeds(look.file, *needs);
    }
}

}  // namespace Runtime
