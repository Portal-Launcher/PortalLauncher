// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  The live Modrinth lookup. Public GETs only, no account, no token. It is
 *  gentle on purpose: a pause between requests, a disk cache, a bounded retry
 *  after 429 and 5xx, and a User-Agent that says who is asking. To learn which
 *  loader a jar needs it reads the jar's index and one small file out of it, and
 *  keeps the answer for good, since a jar with that hash never changes. The first
 *  request for a jar asks for enough of its end to hold the index, and most often
 *  the small file too, so most jars take one request; the resolver's look ahead
 *  sends those first requests for several jars at once.
 *
 *  Calls block (with a local event loop), so use it from a worker thread. The
 *  network manager is created on first use in the calling thread unless one is
 *  handed in.
 */
#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QNetworkReply>
#include <QSet>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QString>
#include <QUrl>

#include <functional>
#include <memory>
#include <optional>

#include "minecraft/runtime/ModResolver.h"
#include "minecraft/runtime/ModrinthSource.h"

namespace Runtime {

class ModrinthClient : public ModrinthSource, public LooksAhead {
   public:
    struct Config {
        QString baseUrl = QStringLiteral("https://api.modrinth.com/v2");
        QString userAgent = QStringLiteral("PortalLauncher/dev (github.com/Portal-Launcher/PortalLauncher)");
        /** Least time between two requests that really go out. */
        int minIntervalMs = 250;
        int timeoutMs = 20000;
        /** Extra tries after a 429, a 5xx or a dropped connection. */
        int maxRetries = 2;
        /** Pause before a retry after a 5xx or a dropped connection; it grows by this much with every try. */
        int retryBackoffMs = 500;
        /** After a 429 the client waits as long as the server asks, but never longer than this. */
        int maxRateLimitWaitMs = 10000;
        /** Empty turns the cache off. */
        QString cacheDir;
        qint64 cacheSeconds = 6 * 60 * 60;
        /** Off: nobody is asked, and answers of any age do. */
        bool online = true;
        /** Looked at while waiting. Once it says yes, whatever is under way is dropped and nothing more is asked. */
        std::function<bool()> stop;
    };

    struct Response {
        /** HTTP status, 0 when there was no answer at all */
        int status = 0;
        QByteArray body;
        QString error;
        bool fromCache = false;
    };

    explicit ModrinthClient(const Config& config, QNetworkAccessManager* manager = nullptr);
    ~ModrinthClient() override;

    Lookup<ModrinthProject> project(const QString& idOrSlug) override;
    Lookup<QList<ModrinthVersion>> versions(const QString& idOrSlug, const QStringList& loaders, const QString& gameVersion) override;
    Lookup<LoaderNeeds> declaredNeeds(const ModrinthFile& file) override;
    /**
     * Sends the first request for each of these jars, a few at a time, and reads what came back in the order
     * given, so declaredNeeds then answers without asking. One try each: a jar that did not come is left to
     * declaredNeeds, which asks again with the retry rules and reports what went wrong.
     */
    void lookAhead(const QList<ModrinthFile>& files) override;

    /**
     * One GET with the pacing, cache and retry rules above. A host that gave no answer at all, retries included, is
     * not asked again by this client: with the network gone, twenty mods would each wait for it on their own. What it
     * once said, however long ago, is then used instead.
     */
    Response get(const QUrl& url);

    QUrl projectUrl(const QString& idOrSlug) const;
    QUrl versionsUrl(const QString& idOrSlug, const QStringList& loaders, const QString& gameVersion) const;

    /** Requests that went to the network, cache hits not counted. */
    int networkRequests() const { return m_networkRequests; }

   private:
    /** What arrived of a jar: `bytes` from `from` on, all of it when `whole`. */
    struct Piece {
        qint64 from = 0;
        QByteArray bytes;
        bool whole = false;
    };

    QNetworkAccessManager* manager();
    QNetworkRequest rangeRequest(const QUrl& url, qint64 from, qint64 length) const;
    /** Part of a file. A server that answers with all of it fills `whole`, and is not asked again. */
    std::optional<QByteArray> getRange(const QUrl& url, qint64 from, qint64 length, QByteArray& whole);
    /** The needs in a jar, its index and files read from `first` where they lie in it. Nothing when a read failed. */
    std::optional<LoaderNeeds> lookInto(const ModrinthFile& file, const Piece& first);
    /** What is already known about a jar: from this run, or kept on disk under its hash. */
    std::optional<LoaderNeeds> knownNeeds(const ModrinthFile& file) const;
    void keepNeeds(const ModrinthFile& file, const LoaderNeeds& needs);
    void pace();
    bool stopped() const { return m_config.stop && m_config.stop(); }
    /** Whether asking there is of no use: offline, stopped, or it has not answered before. */
    bool pointless(const QUrl& url) const { return !m_config.online || stopped() || m_silent.contains(url.host()); }
    void waitFor(int milliseconds) const;
    void waitFor(QNetworkReply* reply) const;
    QString cachePath(const QUrl& url) const;
    bool readCache(const QUrl& url, QByteArray& body, bool ofAnyAge = false) const;
    void writeCache(const QUrl& url, const QByteArray& body) const;
    void forgetCache(const QUrl& url) const;

    Config m_config;
    QNetworkAccessManager* m_manager = nullptr;
    std::unique_ptr<QNetworkAccessManager> m_ownManager;
    QElapsedTimer m_sinceLastRequest;
    bool m_requestedBefore = false;
    int m_networkRequests = 0;
    QSet<QString> m_silent;
    /** Jars looked into by this client, by address: also those without a hash, or with no cache folder. */
    QHash<QString, LoaderNeeds> m_lookedInto;
};

}  // namespace Runtime
