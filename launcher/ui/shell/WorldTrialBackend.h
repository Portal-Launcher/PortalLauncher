// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace Portal {

class InstanceItem;

// Trying one world on another version, for the page that shows it. The trial itself goes on without the page.
class WorldTrialView : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY targetChanged)
    // The world's folder in saves/, and how the player calls it.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY targetChanged)
    Q_PROPERTY(QString worldName MEMBER m_worldName NOTIFY targetChanged)
    // It is on the screen, so what comes out need not be said a second time.
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY shownChanged)

    // "none", "working" on this world, "other" while another one is tried
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // copy, fetch, start, open, look, compare
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    // What it is tried on.
    Q_PROPERTY(QString trying READ trying NOTIFY changed)
    // Why the last one came to nothing.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // { target, minecraft, loader, loaderVersion, packVersionId, at, stale, over, updates, adds, off: [title], outcome, title,
    // detail, lines: [{ tone, title, detail }] }; see WorldTrial::result()
    Q_PROPERTY(QVariantMap result READ result NOTIFY changed)

    // For an instance made from a pack: "none", "looking", "ready", "newest", "failed"; and { version, versionId, minecraft, url }.
    Q_PROPERTY(QString packState READ packState NOTIFY packChanged)
    Q_PROPERTY(QVariantMap pack READ pack NOTIFY packChanged)
    // The backups before the change are being made.
    Q_PROPERTY(bool backingUp READ backingUp NOTIFY changed)
    // The mods follow the instance to its new version; and how many did not get there, -1 for none of them.
    Q_PROPERTY(bool bringing READ bringing NOTIFY changed)
    Q_PROPERTY(int left READ left NOTIFY changed)

   public:
    explicit WorldTrialView(QObject* parent = nullptr);
    ~WorldTrialView() override;

    static void registerTypes(const char* uri);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QString folder() const { return m_folder; }
    void setFolder(const QString& folder);
    bool shown() const { return m_shown; }
    void setShown(bool shown);

    QString state() const;
    QString step() const;
    double progress() const;
    bool asking() const;
    QString trying() const;
    QString problem() const { return m_problem; }
    QVariantMap result() const { return m_result; }
    QString packState() const { return m_packState; }
    QVariantMap pack() const { return m_pack; }
    bool backingUp() const { return m_backingUp; }
    bool bringing() const { return m_bringing; }
    int left() const { return m_left; }

    // Tries it on a Minecraft version with the loader the instance has ("" for none).
    Q_INVOKABLE void start(const QString& minecraft, const QString& loader, const QString& loaderVersion);
    Q_INVOKABLE void startPack();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void lookForPack();
    // Puts the result away, to try another version.
    Q_INVOKABLE void again();
    // Backs these worlds up before the instance changes for real. Ends in backedUp.
    Q_INVOKABLE void backUp(const QStringList& folders);
    // After the instance changed: its mods become the ones the world was tried with. Ends in modsBrought.
    Q_INVOKABLE void bringMods();
    // Scripted runs show every state without a game.
    Q_INVOKABLE void lab(const QVariantMap& command);

   signals:
    void targetChanged();
    void shownChanged();
    void changed();
    void packChanged();
    void backedUp(bool ok, const QString& problem);
    void modsBrought(bool all);

   private:
    bool mine() const;
    void read();
    void settle();
    void anotherWorld();

    QPointer<InstanceItem> m_item;
    QString m_folder;
    QString m_worldName;
    bool m_shown = false;
    QString m_problem;
    QVariantMap m_result;
    QString m_packState = QStringLiteral("none");
    QVariantMap m_pack;
    bool m_backingUp = false;
    bool m_bringing = false;
    int m_left = 0;
    int m_round = 0;  // whose mods they are: moves on with the world that is looked at
    QJsonObject m_bring;  // what the result says about the mods
    QJsonObject m_doing;  // the same while it is being done
    QVariantMap m_lab;
};

}  // namespace Portal
