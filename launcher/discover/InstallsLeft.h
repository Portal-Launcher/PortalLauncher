// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>

// Installs that were asked for and are not in yet, kept so that closing Portal, a crash or a power cut does not lose them.
namespace Discovery {

struct InstallLeft {
    QString key;
    // Empty for a modpack: that becomes an instance of its own.
    QString instance;
    // Empty for the newest one that fits.
    QString version;
    QString title;
    // Several favorites into one instance are one job.
    QStringList many;
    // What Discover knew of each project, so it can be asked for again without a search.
    QList<QVariantMap> hits;
    qint64 since = 0;

    bool sameAs(const InstallLeft& other) const { return key == other.key && instance == other.instance && many == other.many; }
};

// After this long nobody waits for it any more.
constexpr qint64 kInstallsLeftFor = 14LL * 24 * 3600 * 1000;

QJsonArray writeLeft(const QList<InstallLeft>& all);
QList<InstallLeft> readLeft(const QJsonArray& all, qint64 now);

// What still has to go in: `has` says whether a project is in an instance by now (no instance: whether there is one of that
// pack), `there` whether the instance is still in the library.
QList<InstallLeft> stillWanted(const QList<InstallLeft>& all, const std::function<bool(const QString& key, const QString& instance)>& has,
                               const std::function<bool(const QString& instance)>& there);

// Both lists as one, each thing once.
QList<InstallLeft> together(QList<InstallLeft> first, const QList<InstallLeft>& then);

}  // namespace Discovery
