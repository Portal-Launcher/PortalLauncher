// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <functional>

class ModrinthPackExportTask;

namespace Portal {

// The player's instances as lists on their account: what to download for each, never the files and never a world. One can
// be saved by hand; the ones that are played are saved by themselves, a few a day, while nobody plays. On another PC the
// lists wait in the library, and nothing is downloaded there before somebody asks for it.
//
// One for the launcher, whatever windows are open.
class PackShelf : public QObject {
    Q_OBJECT

   public:
    // `title` is empty when it worked; `leftOut` counts the files that come from no site.
    struct Saved {
        bool ok = false;
        QString name;
        QString why;
        int leftOut = 0;
    };

    static PackShelf* get();
    static void start();

    // The list as this PC has it, by key: { name, minecraft, loader, loaderVersion, mods, left, blob, size, at, device,
    // auto, played, pack } or { gone, at }. Empty while signed out.
    static QJsonObject all();
    // What was brought from another PC goes in without being sent again.
    static void takeIn(const QJsonObject& changed);
    static void store(const QJsonObject& entries);
    // The instance here each key was saved from.
    static QJsonObject here();

    void save(const QString& instanceId, const std::function<void(const Saved&)>& then);
    bool busy() const { return !m_task.isNull() || m_sending; }
    // The service had no room for another list; what is there stays.
    static bool full();

   signals:
    void changed();

   private:
    explicit PackShelf(QObject* parent);

    struct Made {
        QString key;
        QJsonObject entry;
        QString error;
        bool full = false;
    };
    void make(const QString& instanceId, bool byHand, const std::function<void(const Made&)>& then);
    void send(const QString& instanceId, bool byHand, const QString& account, const QByteArray& index, QStringList left, const std::function<void(const Made&)>& then);
    bool quiet() const;
    void round();
    void marked(const QHash<QString, QString>& marks);
    void next();
    void finishRound();
    void tidy();

    QPointer<ModrinthPackExportTask> m_task;
    bool m_sending = false;
    QTimer m_clock;
    // A round: what is still to be saved, with its mark, and what came of it so far.
    QString m_account;
    QList<std::pair<QString, QString>> m_todo;
    QJsonObject m_made;
    QJsonObject m_marks;
    bool m_inRound = false;
    bool m_byHand = false;
};

}  // namespace Portal
