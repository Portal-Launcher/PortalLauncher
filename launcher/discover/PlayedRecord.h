// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>

// How long each project was really played with, on this PC: what a player can speak for. An instance only knows its own
// hours, so without this a mod added yesterday would claim all of them, and one that was thrown out would claim none.
namespace Discovery {

class PlayedRecord {
   public:
    struct One {
        qint64 seconds = 0;
        QString version;  // the version played last, and the game's
        QString game;
        qint64 last = 0;  // when, in milliseconds
        bool operator==(const One&) const = default;
    };

    PlayedRecord() = default;
    // A file of a newer Portal is read as far as it is understood and never written over.
    explicit PlayedRecord(const QJsonObject& file);
    QJsonObject json() const;
    bool writable() const { return m_writable; }

    // A game of `seconds` ended in which this was there.
    void add(const QString& key, qint64 seconds, const QString& version, const QString& game, qint64 at);
    // What was played before this was kept, as far as it can be known: once, and never less than what is here.
    void begin(const QHash<QString, One>& before);
    bool begun() const { return m_begun; }

    One of(const QString& key) const { return m_all.value(key); }
    qsizetype size() const { return m_all.size(); }

   private:
    QHash<QString, One> m_all;
    bool m_begun = false;
    bool m_writable = true;
};

}  // namespace Discovery
