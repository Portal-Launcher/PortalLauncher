// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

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
    QString text;
};

// One read-only request to Modrinth or CurseForge through the launcher's own
// network access, so proxies, the user agent and the CurseForge key apply.
// `done` runs on the owner's thread and never after the owner is gone.
QPointer<QNetworkReply> fetch(QObject* owner, const QUrl& url, std::function<void(const Reply&)> done);
// The same with a JSON body, for the calls that look many things up at once.
QPointer<QNetworkReply> fetchPost(QObject* owner, const QUrl& url, const QByteArray& json, std::function<void(const Reply&)> done);

// Scripted runs pull the plug with this to look at the offline states. Requests then
// fail the way they do without a connection, and nothing is sent.
void setPretendOffline(bool on);
bool pretendOffline();

QString apiBase(const QString& source);
// The local stand-in a scripted run points both sites at; empty in every other run.
QString standInBase();
QString modrinthBase();
QString curseforgeBase();

}  // namespace Discovery
