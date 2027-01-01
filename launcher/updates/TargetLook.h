// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

#include "UpdateFacts.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverMatch.h"

namespace Updates {

// What there is for a set of files on another Minecraft version or loader: what each of them is, the newest build that fits,
// and the projects those builds need besides. Asks in batches, and changes nothing.
class TargetLook : public QObject {
    Q_OBJECT

   public:
    struct Name {
        QString title;
        QString slug;
    };

    TargetLook(QList<Have> haves, Discovery::Target target, QStringList channels, QObject* parent = nullptr);
    // Projects that are there although they are not asked about.
    void setHere(const QSet<QString>& keys) { m_here = keys; }
    void start();
    // The same for builds that were picked by somebody else: only what they need is looked for. Ends in `finished` again.
    void follow(const QList<Build>& builds);
    void stop() { m_ended = true; }

    // By the key of the file.
    const QHash<QString, Build>& current() const { return m_current; }
    const QHash<QString, Build>& newest() const { return m_newest; }
    // By project: what goes in besides. One with no build for the target is not in it.
    const QHash<QString, Build>& needed() const { return m_needed; }
    const QHash<QString, Name>& names() const { return m_names; }

   signals:
    // `problem` is Discovery's word for what went wrong with a site, empty when nothing did.
    void finished(const QString& problem);

   private:
    void byProject();
    void flameFiles();
    void wantedBy(const Build& build);
    void needs(int depth);
    void nameThem();
    void part(const Discovery::Reply& reply, const std::function<void(const QByteArray&)>& read);
    void end(const QString& problem);

    QList<Have> m_haves;
    Discovery::Target m_target;
    QStringList m_channels;
    QSet<QString> m_here;
    QSet<QString> m_asked;
    QHash<QString, QString> m_wanted;  // project -> the very build that is asked for, when one is
    QHash<QString, QString> m_flameNewest;
    QHash<QString, Build> m_current;
    QHash<QString, Build> m_newest;
    QHash<QString, Build> m_needed;
    QHash<QString, Name> m_names;
    std::function<void()> m_next;
    int m_pending = 0;
    bool m_ended = false;
};

}  // namespace Updates
