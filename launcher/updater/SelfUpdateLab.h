// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

#include <memory>
#include <stop_token>

#include "SelfUpdatePort.h"

namespace SelfUpdate {

// The lab's releases: a feed folder instead of GitHub, for the scripted walks and the tests. Never in a
// program someone uses: the Service makes one only for a scripted run with PORTAL_UPDATE_FEED set, and the
// real engine (libraries/portal-update) is never pointed anywhere but Portal's own releases.
//
//   <feed>/releases.json                  [{ "version", "published", "notes", "page", "prerelease" }]
//   <feed>/<version>/portal-files.json    { "version", "files": [{ "path", "size", "sha256" }] }
//   <feed>/<version>/files/<path>         the files themselves
//
// A staging folder is laid out the way the engine lays one out: stage.json, and files/<path> for every file
// fetched. PORTAL_UPDATE_FEED_SPEED is how many bytes a second a fetch may take (8 MB by default), so a picture
// can catch one half way; a stop keeps what was fetched, and the next stage picks up from there.
class FeedPort : public EnginePort {
    Q_OBJECT

   public:
    FeedPort(QString installDir, QString helper, QString oldUpdater, QString dataDir, QString feed, QObject* parent = nullptr);
    ~FeedPort() override;

    void releases(bool beta, std::function<void(const QList<Release>&, const QString& error)> done) override;
    void stage(const Release& release,
               const QString& staging,
               bool background,
               std::function<void(const Progress&)> progress,
               std::function<void(const QString& error, bool stopped)> done) override;
    void stop() override;
    bool complete(const QString& staging) const override;
    void discard(const QString& path) override;

   private:
    struct Post;

    QString m_feed;
    std::shared_ptr<Post> m_post;
    std::stop_source m_feedStop;
    int m_feedRun = 0;
    std::function<void(const Progress&)> m_feedProgress;
    std::function<void(const QString&, bool)> m_feedDone;
};

}  // namespace SelfUpdate
