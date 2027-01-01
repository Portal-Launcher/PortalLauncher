// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QFutureWatcher>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>
#include <QtConcurrent>

#include <functional>

namespace Discovery {

// What a request came back with, in the terms the page speaks.
struct Reply {
    bool ok = false;
    int status = 0;
    QByteArray body;
    // "" when it worked; otherwise offline, rateLimited, server, notFound or failed.
    QString problem;
    int retryAfter = 0;
    // When a site that counts by the hour (GitHub) has given its last answer for now: when it starts again, in
    // milliseconds. 0 otherwise, also on a good answer that was not the last one.
    qint64 freeAt = 0;
    QString text;
    // Not from now: the server's last good answer, kept on this PC. In milliseconds, 0 for an answer from now.
    qint64 savedAt = 0;
    // What fetchNewer() sends the next time, to be told whether there is anything newer.
    QByteArray tag;
};

// One read-only request to Modrinth or CurseForge through the launcher's own
// network access, so proxies, the user agent and the CurseForge key apply.
// `done` runs on the owner's thread and never after the owner is gone.
QPointer<QNetworkReply> fetch(QObject* owner, const QUrl& url, std::function<void(const Reply&)> done);
// The same for a list that is asked for again and again: with the `tag` of the last answer, one that has not changed
// comes back as `status` 304 with nothing in it, and counts as ok.
QPointer<QNetworkReply> fetchNewer(QObject* owner, const QUrl& url, const QByteArray& tag, std::function<void(const Reply&)> done);
// For what is only read: a search, somebody's page, what is new in a version. A good answer is kept, and when the
// server cannot be reached the last one takes its place, with `savedAt` set. Never for a question whose answer is
// acted on: "is there an update" has no answer without a connection.
QPointer<QNetworkReply> fetchKept(QObject* owner, const QUrl& url, std::function<void(const Reply&)> done);
// The same as fetch() with a JSON body, for the calls that look many things up at once.
QPointer<QNetworkReply> fetchPost(QObject* owner, const QUrl& url, const QByteArray& json, std::function<void(const Reply&)> done);

// Runs `work` on a pool thread and hands what it made to `done` on the owner's thread, never
// after the owner is gone. For what should not hold the window up: reading a long answer
// (a version list runs past a megabyte), or a file.
template <typename T>
void offThread(QObject* owner, std::function<T()> work, std::function<void(const T&)> done)
{
    auto* watcher = new QFutureWatcher<T>(owner);
    QObject::connect(watcher, &QFutureWatcherBase::finished, owner, [watcher, done = std::move(done)] {
        watcher->deleteLater();
        done(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}

// Scripted runs pull the plug with this to look at the offline states. Requests then
// fail the way they do without a connection, and nothing is sent.
void setPretendOffline(bool on);
bool pretendOffline();
// Nothing gets through right now, so an answer from the disk is all there is.
bool pointless();

QString apiBase(const QString& source);
// The local stand-in a scripted run points both sites at; empty in every other run.
QString standInBase();
QString modrinthBase();
// The way Modrinth takes many ids at once, ready for an address.
QString idList(const QStringList& ids);
QString curseforgeBase();

}  // namespace Discovery
