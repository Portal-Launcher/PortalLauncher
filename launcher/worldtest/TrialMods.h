// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

#include "TrialVerdict.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverInstall.h"
#include "discover/DiscoverMatch.h"
#include "updates/UpdateFacts.h"

namespace WorldTest {

// Brings the mods in the copy to the version that is tried, the way updating them in Portal would: the newest build that
// fits, what it needs besides, and nothing for a mod that has none.
class TrialMods : public QObject {
    Q_OBJECT

   public:
    // `folder` is the copy's mods folder. With `only`, just these files are looked at: the rest came with the new pack.
    TrialMods(QString folder, Discovery::Target target, QStringList channels, QObject* parent = nullptr);
    // Where the player's own downloads are, and where what is used of them is kept until the real instance has it. The
    // player's files are only read.
    void setHand(QString downloads, QString keep) { m_downloads = std::move(downloads), m_keep = std::move(keep); }
    void setOnly(const QSet<QString>& files) { m_only = files; }
    void start();
    void stop();
    // Of what Outcome::taken says, the first mod only a person can download whose file is not there any more; else empty.
    static QString lost(const QJsonArray& taken, const QString& keep);

    struct Outcome {
        QHash<QString, QString> titles;  // file name -> the mod's name, of the old files and the new ones
        QStringList without;             // no build for this version
        QList<ByHand> byHand;            // there is one, but only a person may download it, and has not yet
        QStringList unsure;              // files neither site knows; left as they are
        // The same for whoever does it to the real instance: { key, title, old, from, file, to, slug, origin, site, raw } for
        // each new file, and { file, title } for each that was left out of the copy.
        QJsonArray taken;
        QJsonArray off;
        int changed = 0;
        int added = 0;
    };
    const Outcome& outcome() const { return m_out; }

   signals:
    void progressed(double done);
    // Empty when it went well; else why not, in a sentence.
    void finished(const QString& problem);

   private:
    void ask();
    void part(const Discovery::Reply& reply, const std::function<void(const QByteArray&)>& read);
    void settle();
    void needs(int depth);
    void names();
    void fetch();
    void byHandFirst();
    void end(const QString& problem);
    void take(const Updates::Build& build, const Updates::Have* instead, const QString& title);
    void leaveOut(const Discovery::InstallStep& step);

    QString m_folder;
    Discovery::Target m_target;
    QStringList m_channels;
    QSet<QString> m_only;
    QList<Updates::Have> m_haves;
    QSet<QString> m_here;  // projects that are in the copy or will be
    QHash<QString, Updates::Build> m_current;
    QHash<QString, Updates::Build> m_newest;
    QHash<QString, QString> m_flameNewest;
    QHash<QString, QString> m_projectNames;
    QSet<QString> m_wanted;
    QList<Discovery::InstallStep> m_steps;
    QString m_downloads;
    QString m_keep;
    Outcome m_out;
    Task::Ptr m_files;
    int m_pending = 0;
    std::function<void()> m_next;
    bool m_ended = false;
};

}  // namespace WorldTest
