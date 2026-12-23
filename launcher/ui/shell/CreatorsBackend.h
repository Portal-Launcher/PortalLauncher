// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

namespace Portal {

class Discover;
class StorefrontBackend;
class Window;

// The people and groups on Modrinth and CurseForge whose work the player follows. Kept on this PC
// in portal-creators.json, and with the account when settings are. Only the player sees it: neither
// site is told, and nobody on Portal is.
//
// A creator is { key, name, face }; the key is "modrinth:u:<id>", "modrinth:o:<id>" for a group,
// or "curseforge:<id>", so a creator who changes their name stays the same one.
class CreatorsBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    // Everybody followed, by name.
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    // The creator page that is open: { key, name, face, about, group, state, items }, where state is
    // "loading", "ready", "offline", "failed" or "gone".
    Q_PROPERTY(QVariantMap page READ page NOTIFY pageChanged)

   public:
    // As many as anybody can still care about, and as many as fit in one synced document.
    static constexpr int kMost = 300;

    CreatorsBackend(Discover* discover, StorefrontBackend* store, QObject* parent = nullptr);
    static CreatorsBackend* of(Window* window);
    // Somebody who follows nobody pays nothing: this makes one a while after the start, only when there is a list.
    static void startFor(Window* window);
    static QString storePath();

    int revision() const { return m_revision; }
    int count() const;
    QVariantList list() const;
    QVariantMap page() const { return m_page; }

    Q_INVOKABLE bool follows(const QString& key) const;
    Q_INVOKABLE void toggle(const QVariantMap& creator);
    // Who made a project Discover knows, or nothing when its site did not say.
    Q_INVOKABLE QVariantMap makerOf(const QVariantMap& hit) const;
    Q_INVOKABLE void open(const QVariantMap& creator);
    Q_INVOKABLE void retry();

    // Looks for new releases now, unless that was done a short while ago.
    void check(bool force = false);

   signals:
    void changed();
    void pageChanged();
    void full();

   private:
    struct Release {
        QString creator;
        QVariantMap hit;
        QString version;
        double when = 0;
        bool fresh = false;
    };
    struct Round;

    void load();
    void save() const;
    void loadReleases();
    void saveReleases() const;
    void set(const QString& key, const QJsonValue& value);
    void take(const std::shared_ptr<Round>& round);
    void announce(const Release& release, const QString& name) const;
    void readVersions(const std::shared_ptr<Round>& round);
    void showPage(const QString& state);
    void findFace(const QString& key);

    Discover* m_discover;
    StorefrontBackend* m_store;
    int m_revision = 0;
    // key → { name, face, at }, or false for one that was let go: that travels to other PCs too.
    QJsonObject m_all;
    QList<Release> m_releases;
    double m_checked = 0;
    // For each creator, how far their releases have been told: one who could not be asked is caught up on later.
    QJsonObject m_told;
    bool m_checking = false;
    QTimer m_clock;
    QVariantMap m_page;
    int m_pageRound = 0;
};

}  // namespace Portal
