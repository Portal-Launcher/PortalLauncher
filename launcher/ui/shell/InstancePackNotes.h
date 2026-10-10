// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

namespace Portal {

class InstanceItem;

// What the makers of a modpack wrote about one version of it: the newer one
// that is waiting when there is one, else the one that is installed. Asked for
// from the pack's site only while somebody is looking (`active`), once per
// version, and kept for the rest of the run.
class InstancePackNotes : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // "": nothing to ask (not a pack, or nothing known about its version). "loading", "ready", or "none" when the site has no notes.
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString notes READ notes NOTIFY changed)
    // The version the notes are about, and whether that is the newer one that is waiting.
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(bool forUpdate READ forUpdate NOTIFY changed)
    // The newer version that is waiting, empty when the pack is up to date (or nobody has checked).
    Q_PROPERTY(QString updateVersion READ updateVersion NOTIFY changed)
    // What Discover calls the pack, for opening its page there.
    Q_PROPERTY(QString projectKey READ projectKey NOTIFY instanceChanged)

   public:
    explicit InstancePackNotes(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    bool active() const { return m_active; }
    void setActive(bool active);
    QString state() const { return m_state; }
    QString notes() const { return m_notes; }
    QString version() const { return m_version; }
    bool forUpdate() const { return m_forUpdate; }
    QString updateVersion() const;
    QString projectKey() const;

    // The file of a CurseForge pack that goes by a version name, from the site's list of its files; 0 when none does.
    static int flameFileFor(const QByteArray& filesJson, const QString& versionName);

   signals:
    void instanceChanged();
    void activeChanged();
    void changed();

   private:
    void refresh();
    void ask();
    void finish(const QString& key, const QString& notes);
    void set(const QString& state, const QString& notes);

    QPointer<InstanceItem> m_item;
    bool m_active = false;
    QString m_state;
    QString m_notes;
    QString m_version;
    bool m_forUpdate = false;
    // What is being asked about right now; an answer for anything else is only remembered.
    QString m_key;
};

}  // namespace Portal
