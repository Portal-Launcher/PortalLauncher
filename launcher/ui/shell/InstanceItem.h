// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include "BaseInstance.h"
#include "ShellStore.h"

class LaunchTask;

namespace Portal {

class Library;

// One instance as the interface sees it. Cheap facts come straight from the
// instance; slow ones (game version, loader, mod count, newest screenshot)
// are read on a worker thread and cached, so the library can show thousands
// of instances without touching the disk on the GUI thread.
class InstanceItem : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString instanceId READ instanceId CONSTANT)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed)
    Q_PROPERTY(QUrl icon READ icon NOTIFY changed)
    Q_PROPERTY(QString iconKey READ iconKey NOTIFY changed)
    Q_PROPERTY(QString group READ group NOTIFY changed)
    Q_PROPERTY(QUrl cover READ cover NOTIFY coverChanged)
    Q_PROPERTY(bool coverPixelated READ coverPixelated NOTIFY coverChanged)
    Q_PROPERTY(QColor coverColor READ coverColor NOTIFY coverChanged)
    Q_PROPERTY(QString mcVersion READ mcVersion NOTIFY detailsChanged)
    Q_PROPERTY(QString loader READ loader NOTIFY detailsChanged)
    Q_PROPERTY(QString loaderVersion READ loaderVersion NOTIFY detailsChanged)
    Q_PROPERTY(int modCount READ modCount NOTIFY detailsChanged)
    Q_PROPERTY(double lastPlayed READ lastPlayed NOTIFY changed)
    Q_PROPERTY(double created READ created CONSTANT)
    Q_PROPERTY(int playtime READ playtime NOTIFY changed)
    Q_PROPERTY(bool pinned READ pinned NOTIFY pinnedChanged)
    Q_PROPERTY(bool running READ running NOTIFY activityChanged)
    Q_PROPERTY(bool launching READ launching NOTIFY activityChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
    Q_PROPERTY(int updateCount READ updateCount NOTIFY changed)
    Q_PROPERTY(QString shareRole READ shareRole NOTIFY changed)
    Q_PROPERTY(bool broken READ broken NOTIFY changed)
    Q_PROPERTY(QString notes READ notes WRITE setNotes NOTIFY changed)
    Q_PROPERTY(QString folder READ folder CONSTANT)

   public:
    InstanceItem(BaseInstance* instance, Library* library);

    BaseInstance* instance() const { return m_instance; }
    Library* library() const { return m_library; }

    QString instanceId() const { return m_id; }
    QString name() const;
    void setName(const QString& name);
    QUrl icon() const;
    QString iconKey() const;
    QString group() const;
    QUrl cover() const;
    bool coverPixelated() const;
    // Flat colour to show until the art is ready; transparent when it is not known.
    QColor coverColor() const;
    // True while the cover is one of the default pictures rather than something chosen or a screenshot.
    bool usesDefaultCover() const;
    // Moves along the default pictures from this instance's own pick; the library
    // view uses it to keep two neighbours from showing the same one.
    void setCoverStep(int step);
    QString mcVersion() const { return m_details.mcVersion; }
    QString loader() const { return m_details.loader.isEmpty() ? QStringLiteral("Vanilla") : m_details.loader; }
    QString loaderVersion() const { return m_details.loaderVersion; }
    int modCount() const { return m_details.modCount; }
    double lastPlayed() const;
    double created() const { return m_created; }
    int playtime() const;
    bool pinned() const;
    bool running() const { return m_gameUp; }
    bool launching() const { return m_busy && !m_gameUp; }
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }
    int updateCount() const;
    QString shareRole() const;
    bool broken() const;
    QString notes() const;
    void setNotes(const QString& notes);
    QString folder() const;
    QString screenshotPath() const { return m_details.screenshot; }
    // The newest screenshot is the cover unless it is black (taken while the game was loading, say).
    bool shotIsUsable() const;

    // Called by Library around a launch it started, before the launch task exists.
    void markLaunchRequested();
    void markLaunchOver();

    void bumpIcon();
    void refreshDetails(bool force = false);
    void notifyChanged() { emit changed(); }
    void notifyCover();
    void notifyPinned() { emit pinnedChanged(); }

   signals:
    void changed();
    void coverChanged();
    void detailsChanged();
    void pinnedChanged();
    void activityChanged();
    void progressChanged();

   private:
    void attachLaunchTask(LaunchTask* task);
    void setActivity(bool busy, bool gameUp);
    void applyDetails(const Store::Details& details);
    void refreshCoverColor();

    QPointer<BaseInstance> m_instance;
    Library* m_library;
    QString m_id;
    Store::Details m_details;
    double m_created = 0;
    bool m_busy = false;
    bool m_gameUp = false;
    double m_progress = 0;
    QString m_stage;
    int m_iconRevision = 0;
    int m_coverStep = 0;
    // Average colour of a cover the person picked from disk, worked out off the GUI thread.
    QString m_customColorPath;
    QColor m_customColor;
    bool m_scanning = false;
};

}  // namespace Portal
