// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <functional>

namespace Portal {

class InstanceItem;
class Library;

// The same server in the lists of other instances, for one that is kept private from now on. They are only looked
// for; taking the server out of them is a second step the person agrees to. Each list is copied first, into the
// "backups" folder of its instance, and the list of an instance that is running waits: the game writes its own list
// back when it closes. What waits is written down with the private servers, for when Portal is closed before that.
class ServerCopies : public QObject {
    Q_OBJECT
   public:
    // One for the whole library, so what waits for a game goes on waiting after its page is closed.
    static ServerCopies* of(Library* library);

    // Reads the lists on a worker. `found` gets [{ id, name, running }], on the window's thread and only while
    // `context` is there.
    void find(const QString& address, const QString& exceptId, QObject* context, const std::function<void(const QVariantList&)>& found);
    void takeOut(const QString& address, const QStringList& instanceIds);

   private:
    struct List {
        QString id;
        QString name;
        QString file;
        QString backups;
    };
    struct Waiting {
        QString id;
        QString address;
        // Once in a session: a list that cannot be written is said once, and tried again at the next start.
        bool tried = false;
    };

    explicit ServerCopies(Library* library);
    static List listOf(const InstanceItem* item);
    static bool busy(const InstanceItem* item);
    void takeOutNow(const QString& address, const QList<List>& lists);
    void lookAtWaiting();
    void keepWaiting();

    Library* m_library;
    QList<Waiting> m_waiting;
};

}  // namespace Portal
