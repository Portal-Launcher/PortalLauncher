// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

class BaseInstance;

namespace Portal {

class InstanceItem;

// What the player sees of the sandbox (sandbox/GameBox.h): the folders an instance was given, what it was kept from the last
// time, and the questions a game in it raises. The switches themselves are in the settings tables.
class GameSandbox : public QObject {
    Q_OBJECT
    // False where there is none, and then nothing of it is shown.
    Q_PROPERTY(bool offered READ offered CONSTANT)
    // Counts up with every change, for bindings on the calls below.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

   public:
    static GameSandbox* get();

    bool offered() const;
    int revision() const { return m_revision; }

    Q_INVOKABLE QStringList folders(const QString& instanceId) const;
    // Gives the instance a folder. What is wrong with it, or empty. It counts from the next start.
    Q_INVOKABLE QString allow(const QString& instanceId, const QString& folder);
    Q_INVOKABLE void forget(const QString& instanceId, const QString& folder);
    // Asks for a folder in the window of the system. What is wrong with it, or empty.
    Q_INVOKABLE QString choose(const QString& instanceId);
    // What the last game was kept from: [{ title, detail, folder, danger }]. `folder` only where it could be allowed and is not.
    Q_INVOKABLE QVariantList stopped(const QString& instanceId) const;
    // Starts the game without the sandbox, this once.
    Q_INVOKABLE void playWithout(Portal::InstanceItem* item);

    // A game began, and it is over.
    void watch(BaseInstance* instance);
    void over(const QString& instanceId);

   signals:
    void changed();

   private:
    explicit GameSandbox(QObject* parent);

    void wasAsked(const QString& instanceId, const QString& what, const QString& mod);
    void pressed(const QString& key);
    void acted(const QString& action, const QString& key);
    void tell(const BaseInstance* instance, const QVariantList& list);
    void invite(BaseInstance* instance);
    void touch();

    int m_revision = 0;
    // What a game wants opened, until the message about it is answered.
    QHash<QString, QUrl> m_asked;
    int m_asking = 0;
};

}  // namespace Portal
