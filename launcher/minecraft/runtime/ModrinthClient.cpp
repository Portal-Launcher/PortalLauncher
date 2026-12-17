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
#include <QTimer>

#include <algorithm>

namespace Runtime {

namespace {

void waitFor(int milliseconds)
{
    if (milliseconds <= 0)
        return;
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

QByteArray jsonList(const QStringList& values)
{
    return QJsonDocument(QJsonArray::fromStringList(values)).toJson(QJsonDocument::Compact);
}

}  // namespace

ModrinthClient::ModrinthClient(const Config& config, QNetworkAccessManager* manager) : m_config(config), m_manager(manager) {}

ModrinthClient::~ModrinthClient() = default;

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

bool ModrinthClient::readCache(const QUrl& url, QByteArray& body) const
{
    if (m_config.cacheDir.isEmpty())
        return false;
    const QFileInfo info(cachePath(url));
    if (!info.exists())
        return false;
    if (info.lastModified().secsTo(QDateTime::currentDateTime()) > m_config.cacheSeconds)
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

    for (int attempt = 0; attempt <= m_config.maxRetries; ++attempt) {
        pace();

        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, m_config.userAgent);
        request.setRawHeader("Accept", "application/json");
        request.setTransferTimeout(m_config.timeoutMs);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

        ++m_networkRequests;
        QNetworkReply* reply = manager()->get(request);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();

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
        if (!worthRetrying || attempt == m_config.maxRetries)
            return response;
        // 429 says how long to wait; the rest back off a little more each time
        const int pause = response.status == 429 ? std::min(std::max(resetSeconds, 1) * 1000, m_config.maxRateLimitWaitMs)
                                                 : m_config.retryBackoffMs * (attempt + 1);
        waitFor(pause);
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

std::optional<QByteArray> ModrinthClient::getRange(const QUrl& url, qint64 from, qint64 length, QByteArray& whole)
{
    if (!whole.isEmpty())
        return whole.mid(from, length);
    for (int attempt = 0; attempt <= m_config.maxRetries; ++attempt) {
        // files come from a content network, not from the API, so there is no rate limit to pace for
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, m_config.userAgent);
        request.setRawHeader("Range", "bytes=" + QByteArray::number(from) + "-" + QByteArray::number(from + length - 1));
        request.setRawHeader("Accept-Encoding", "identity");
        request.setTransferTimeout(m_config.timeoutMs);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

        ++m_networkRequests;
        QNetworkReply* reply = manager()->get(request);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool complete = reply->error() == QNetworkReply::NoError;
        const QByteArray body = reply->readAll();
        reply->deleteLater();

        if (complete && status == 206 && body.size() == length)
            return body;
        if (complete && status == 200) {
            whole = body;
            return whole.mid(from, length);
        }
        if (status >= 400 && status < 500 && status != 429)
            break;
        if (attempt < m_config.maxRetries)
            waitFor(m_config.retryBackoffMs * (attempt + 1));
    }
    return std::nullopt;
}

Lookup<LoaderNeeds> ModrinthClient::declaredNeeds(const ModrinthFile& file)
{
    // named after the jar's hash, so this never goes out of date
    const bool cacheable = !m_config.cacheDir.isEmpty() && !file.sha1.isEmpty();
    const QString cached = QDir(m_config.cacheDir).filePath(QStringLiteral("needs-%1.json").arg(file.sha1));
    if (cacheable) {
        QFile saved(cached);
        if (saved.open(QIODevice::ReadOnly)) {
            if (const std::optional<LoaderNeeds> needs = LoaderNeeds::fromJson(saved.readAll()))
                return Lookup<LoaderNeeds>::success(*needs);
        }
    }

    QByteArray whole;
    const QUrl url(file.url);
    const RangeReader read = [&](qint64 from, qint64 length) { return getRange(url, from, length, whole); };
    const std::optional<QMap<QString, QByteArray>> texts = readFromZip(read, file.size, LoaderNeeds::fileNames());
    if (!texts)
        return Lookup<LoaderNeeds>::failed(QStringLiteral("Modrinth did not send %1").arg(file.fileName));
    LoaderNeeds needs;
    for (auto text = texts->cbegin(); text != texts->cend(); ++text)
        needs.add(text.key(), text.value());
    if (cacheable) {
        QDir().mkpath(m_config.cacheDir);
        const QByteArray json = needs.toJson();
        QSaveFile save(cached);
        if (save.open(QIODevice::WriteOnly) && save.write(json) == json.size())
            save.commit();
    }
    return Lookup<LoaderNeeds>::success(needs);
}

}  // namespace Runtime
