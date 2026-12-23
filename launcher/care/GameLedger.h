// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

// What Portal remembers about the files games are made of: which instance needs which, and for how many days nothing
// has needed one. A file gets in here only when Portal itself saw an instance need it and knows where it can be
// fetched again, so nothing a person put beside them is ever in it. Plain facts, no disk, no clock of its own.
namespace Care {

// Days on which Portal looked at every instance and none needed the file. Days Portal was not open do not count.
constexpr int QuietDays = 14;

struct Need {
    enum class Kind {
        File,    // the game or a library
        Assets,  // a list of sounds and languages, and what is on it
    };
    Kind kind = Kind::File;
    QString path;  // below the data folder, with '/'
    QString name;  // "Minecraft 1.20.1" for the game itself, else empty
    QString sha1;
    QString url;
    qint64 size = 0;
};

// One instance.
struct Home {
    QString name;
    QString stamp;  // changes when what it is made of does
    QList<Need> needs;
    QList<int> majors;  // the Java versions it runs on; empty when nobody says, and then it may be any
    QString java;       // a Java chosen for it by hand
};

class GameLedger {
   public:
    struct Thing {
        enum class Kind { File, Assets, Java };
        Kind kind = Kind::File;
        QString path;
        QString name;
        QString sha1;
        QString url;
        qint64 size = 0;
        int major = 0;
        int quiet = 0;   // days nothing needed it
        qint64 day = 0;  // the last one counted
    };

    // Whether what this instance needs is known and still true.
    bool knows(const QString& root, const QString& stamp) const;
    void saw(const QString& root, const Home& home);
    void chose(const QString& root, const QString& name, const QString& java);
    // The player deleted it in Portal. One that is only not there may be on a drive that is not plugged in.
    void forget(const QString& root);
    // The Java versions Portal fetched itself and nobody changed since.
    void sawJava(const QList<Thing>& there);

    // Every instance was looked at on this day. `chosen` are Java programs picked by hand outside an instance.
    void looked(qint64 day, const QStringList& chosen);

    // What nothing has needed for long enough, and what is on its way there.
    QList<Thing> due() const;
    QList<Thing> waiting() const;
    void gone(const QString& path) { m_things.remove(path); }
    // Instances it remembers that are not among these.
    QStringList away(const QSet<QString>& here) const;
    // Drops what it remembers of ones that are here under a new address: a renamed or moved folder.
    void settle(const QHash<QString, QString>& stampByRoot);

    QJsonObject toJson() const;
    // False when it makes no sense; then nothing is taken over.
    bool fromJson(const QJsonObject& json);

   private:
    struct Kept {
        QString name;
        QString stamp;
        QStringList needs;
        QList<int> majors;
        QString java;
    };
    QHash<QString, Thing> m_things;
    QHash<QString, Kept> m_homes;
};

}  // namespace Care
