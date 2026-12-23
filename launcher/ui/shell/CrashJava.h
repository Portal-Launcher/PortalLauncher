// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include "java/JavaMetadata.h"
#include "tasks/Task.h"

class BaseInstance;

namespace Portal {

class InstanceItem;

// Fetching the Java a crashed instance needs, from the crash row itself. The
// build comes from the same lists the launcher's automatic download reads
// (Mojang's own builds first, then Eclipse Temurin for a version Mojang does
// not publish for this PC), lands in the launcher's Java folder, and every
// instance that asked for it is set to use it, with one message and Undo.
// A build with the heap bug of early Java 25 is never fetched: the next list
// is asked, and when none has a fixed one the person is told which is needed.
//
// One fetch per Java version for the whole launcher: a second instance that
// needs the same Java joins the one under way instead of starting another,
// and leaving it only stops the download when nobody else is waiting on it.
class CrashJava : public QObject {
    Q_OBJECT

   public:
    static CrashJava* instance();
    ~CrashJava() override;

    // `identity` is the crash the request came from; the row of that crash is
    // closed when the Java is in place.
    void get(int major, InstanceItem* item, const QString& identity);
    // This instance no longer waits. The download stops when nobody does.
    void cancel(int major, const QString& instanceId);
    // The version of the Java this instance starts with when that one has the memory bug of early Java 25 builds
    // and the launcher will not replace it by itself, because the person picked it. "" otherwise.
    static QString buggyVersion(BaseInstance* instance);
    // Says so with a message, once for each Java and version.
    void warnOnce(InstanceItem* item);
    // What the crash row shows for this instance and version:
    // { state, major, step, progress, build, error, waiting }. `state` is "" (nothing asked),
    // "listing", "downloading", "failed" or "done"; `waiting` counts the instances in on it.
    QVariantMap view(int major, const QString& instanceId) const;

    // The folder a build may be unpacked into: one plain name under the Java folder, or "" for
    // anything that could reach outside it. Public for the test.
    static QString safeFolder(const QString& name);
    // Which lists to ask, in order: the launcher's own source, then the ones that publish every version.
    static QStringList sources();
    // A folder already there that has no Java program in it: what a download cut off half way leaves.
    static bool leftover(const QString& folder);
    // The program a finished folder starts the game with.
    static QString programIn(const QString& folder);
    // The undo token for an instance's Java settings as they are, and taking it back. Public for the test.
    static QString tokenOf(bool automatic, bool overridden, const QString& path);
    struct Saved {
        bool automatic = false;
        bool overridden = false;
        QString path;
        bool valid = false;
    };
    static Saved readToken(const QString& token);

   signals:
    void changed(int major);
    // The Java is in place and this instance uses it.
    void applied(const QString& instanceId, const QString& path);

   private:
    explicit CrashJava(QObject* parent = nullptr);

    struct Waiter {
        QPointer<InstanceItem> item;
        QString instanceId;
        QString identity;
    };
    struct Fetch {
        int major = 0;
        QString state;
        QString step;
        double progress = -1;
        bool unpacking = false;
        QString error;
        QString build;
        int source = 0;
        // A list had builds for this PC, and the ones with the heap bug of early Java 25 were left out.
        bool passedOverBuggy = false;
        int run = 0;
        QList<Waiter> waiting;
        Java::MetadataPtr meta;
        Task::Ptr task;
        QString target;
        QString job;
    };

    void ask(int major);
    void listArrived(int major, int run);
    void buildArrived(int major, int run);
    void download(int major);
    void finish(int major, bool ok, const QString& reason);
    void fail(int major, const QString& why);
    void apply(Fetch& fetch, const QString& program);
    void showJob(Fetch& fetch);
    void undo(const QString& key);
    void replace(const QString& action, const QString& key);
    void stopAll();
    // The runtime the game version itself names ("java-runtime-delta"), for the first instance that waits.
    QString wantedName(const Fetch& fetch) const;
    // Why the lists had nothing to download, in words for the person.
    QString nonePublished(const Fetch& fetch) const;

    QHash<int, Fetch> m_fetches;
    QHash<QString, QStringList> m_undo;
    // Which Java each of them was about.
    QHash<QString, int> m_undoMajor;
    QHash<QString, QPointer<InstanceItem>> m_offers;
    int m_serial = 0;
};

}  // namespace Portal
