// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <utility>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QUrl>
#include <QVariantMap>

#include "minecraft/MinecraftInstance.h"
#include "InstancePackArt.h"
#include "InstancePoster.h"
#include "ShellListed.h"
#include "ShellStore.h"

class LaunchTask;

namespace Portal {

class Library;

// One instance as the interface sees it. Cheap facts come straight from the
// instance; slow ones (game version, loader, mod count, newest screenshot)
// are read on a worker thread and cached, so the library can show thousands
// of instances without touching the disk on the GUI thread.
class InstanceItem : public QObject, public Listed {
    Q_OBJECT
    Q_PROPERTY(QString instanceId READ instanceId CONSTANT)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed)
    Q_PROPERTY(QUrl icon READ icon NOTIFY changed)
    Q_PROPERTY(QString iconKey READ iconKey NOTIFY changed)
    Q_PROPERTY(QString group READ group NOTIFY changed)
    Q_PROPERTY(QUrl cover READ cover NOTIFY coverChanged)
    Q_PROPERTY(bool coverPixelated READ coverPixelated NOTIFY coverChanged)
    // The person picked the cover themselves, rather than it being the pack's artwork or a screenshot.
    Q_PROPERTY(bool coverChosen READ coverChosen NOTIFY coverChanged)
    Q_PROPERTY(QColor coverColor READ coverColor NOTIFY coverChanged)
    // Without a picture that can fill a card, `cover` is empty and the card is composed from these:
    // a small picture to place (a pack's logo, a small picture the person chose; empty means the
    // icon), and three flat colours taken from that picture or from the icon.
    Q_PROPERTY(QUrl posterMark READ posterMark NOTIFY coverChanged)
    Q_PROPERTY(QSize posterMarkSize READ posterMarkSize NOTIFY coverChanged)
    Q_PROPERTY(QColor posterGround READ posterGround NOTIFY coverChanged)
    Q_PROPERTY(QColor posterAccent READ posterAccent NOTIFY coverChanged)
    Q_PROPERTY(QColor posterPlate READ posterPlate NOTIFY coverChanged)
    // The icon's own size in pixels, so pixel art can be shown at a whole multiple of it.
    Q_PROPERTY(int iconNative READ iconNative NOTIFY coverChanged)
    // The modpack this was made from, as its site names it: { type, project, title, author, summary,
    // page, version }. Empty for an instance that was not made from a pack.
    Q_PROPERTY(QVariantMap pack READ pack NOTIFY coverChanged)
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
    // It was asked to close and is saving.
    Q_PROPERTY(bool closing READ closing NOTIFY closingChanged)
    // "going" while its game is being set aside, "aside" while it stands still, otherwise empty. It is running all along.
    Q_PROPERTY(QString asideState READ asideState NOTIFY asideStateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString stage READ stage NOTIFY progressChanged)
    // True while the game files are being fetched ahead of a launch; progress and stage then speak for that.
    Q_PROPERTY(bool fetching READ fetching NOTIFY activityChanged)
    // How the last start ended when it ended before the game was up: "failed" or "cancelled",
    // for a few seconds afterwards so every Play can say so, then empty again.
    Q_PROPERTY(QString launchEnd READ launchEnd NOTIFY launchEndChanged)
    // Why it failed, in the launcher's words.
    Q_PROPERTY(QString launchEndDetail READ launchEndDetail NOTIFY launchEndChanged)
    // The one thing that fixes it ("java", "signInAgain", "memory"...) and what its button says.
    Q_PROPERTY(QString launchEndFix READ launchEndFix NOTIFY launchEndChanged)
    Q_PROPERTY(QString launchEndFixLabel READ launchEndFixLabel NOTIFY launchEndChanged)
    Q_PROPERTY(int updateCount READ updateCount NOTIFY changed)
    Q_PROPERTY(QString shareRole READ shareRole NOTIFY changed)
    Q_PROPERTY(bool broken READ broken NOTIFY changed)
    // True when the game version could not be read; mcVersion then says so.
    Q_PROPERTY(bool versionKnown READ versionKnown NOTIFY detailsChanged)
    // Something about the instance needs the person's eyes: a damaged version file or a broken version.
    Q_PROPERTY(bool needsAttention READ needsAttention NOTIFY detailsChanged)
    Q_PROPERTY(QString attention READ attention NOTIFY detailsChanged)
    Q_PROPERTY(QString notes READ notes WRITE setNotes NOTIFY changed)
    // Bytes on disk, -1 until the library has measured it (it does when asked to sort or show by size).
    Q_PROPERTY(double size READ sizeBytes NOTIFY sizeChanged)
    Q_PROPERTY(QString folder READ folder CONSTANT)

   public:
    InstanceItem(MinecraftInstance* instance, Library* library);

    MinecraftInstance* instance() const { return m_instance; }
    // What a zip brought that was left out on import, in words ("a pre-launch command, environment variables"); empty if nothing.
    Q_INVOKABLE QString leftOut() const;
    Library* library() const { return m_library; }

    QString instanceId() const { return m_id; }
    QString name() const override;
    void setName(const QString& name);
    QUrl icon() const;
    QString iconKey() const;
    QString group() const override;
    QUrl cover() const;
    bool coverPixelated() const;
    bool coverChosen() const { return !chosenFile().isEmpty(); }
    // Flat colour to show until the art is ready; transparent when it is not known.
    QColor coverColor() const;
    QUrl posterMark() const;
    QSize posterMarkSize() const;
    QColor posterGround() const { return poster().ground; }
    QColor posterAccent() const { return poster().accent; }
    QColor posterPlate() const { return poster().plate; }
    int iconNative() const;
    QVariantMap pack() const;
    // "modrinth" or "flame" and the project; empty for an instance that was not made from a pack.
    QString packType() const;
    QString packProject() const;
    // The site has said something new about the pack.
    void packAnswered();
    // The colours and size of the icon have been worked out.
    void iconFactsArrived();
    // True while the cover is one of the default pictures rather than something chosen or a screenshot.
    bool usesDefaultCover() const override;
    // There are no stock pictures any more, so there is nothing to pick between.
    void setDefaultArt(const QString&) override {}
    // The game version as shown; "Unknown version" when the version file could not be read.
    QString mcVersion() const override;
    bool versionKnown() const { return !m_ready || !m_details.unreadable; }
    // Whether its version and loader have been read. Those of a new one are not at first.
    bool isRead() const { return m_ready; }
    // The loader, "Vanilla" for none, and empty while it is not known (not read yet, or unreadable).
    QString loader() const override;
    QString loaderVersion() const { return m_details.loaderVersion; }
    int modCount() const { return m_contentMods >= 0 && m_contentStamp == m_details.stamp ? m_contentMods : m_details.modCount; }
    // The Content tab has read the mods folder through the launcher's own model; its count is the one
    // the banner, the card and the list say too, until the folder changes.
    void correctModCount(int count);
    double lastPlayed() const override;
    double created() const override { return m_created; }
    int playtime() const;
    bool pinned() const override;
    bool running() const { return m_gameUp; }
    bool launching() const { return m_busy && !m_gameUp; }
    bool closing() const { return m_closing; }
    void setClosing(bool closing)
    {
        if (std::exchange(m_closing, closing) != closing)
            emit closingChanged();
    }
    QString asideState() const { return m_asideState; }
    void setAsideState(const QString& state)
    {
        if (std::exchange(m_asideState, state) != state)
            emit asideStateChanged();
    }
    bool fetching() const { return m_fetching; }
    // Called by Library while it downloads the game files: how far along, and when it is over.
    void setFetching(bool on, double progress = 0, const QString& stage = QString());
    double progress() const { return m_progress; }
    QString stage() const { return m_stage; }
    QString launchEnd() const { return m_launchEnd; }
    QString launchEndDetail() const { return m_launchEndDetail; }
    QString launchEndFix() const { return m_launchEndFix; }
    QString launchEndFixLabel() const { return m_launchEndFixLabel; }
    // Scripted runs only: puts the instance through the states of a launch (preparing, stage,
    // running, failed, cancelled, closed) without anything being started.
    void stageLaunch(const QString& state, double progress, const QString& stage);
    int updateCount() const;
    QString shareRole() const;
    bool broken() const;
    bool needsAttention() const override;
    QString attention() const;
    QString notes() const;
    void setNotes(const QString& notes);
    QString folder() const;
    QString screenshotPath() const { return m_details.screenshot; }
    // The newest screenshot is the cover unless it is black (taken while the game was loading, say).
    bool shotIsUsable() const;

    // Listed
    QObject* object() override { return this; }
    QString id() const override { return m_id; }
    Kind kind() const override;
    bool shared() const override { return !shareRole().isEmpty(); }
    bool hasUpdate() const override { return updateCount() > 0; }
    double playedSeconds() const override { return playtime(); }
    double sizeBytes() const override;
    void notifySize() { emit sizeChanged(); }

    // Called by Library around a launch it started, before the launch task exists.
    void markLaunchRequested();
    // Somebody asked for it to start. For a moment after that another press is still the same one: a
    // double click, or a key held down, never stops what it has just started.
    void noteAsked() { m_asked.start(); }
    bool justAsked() const { return m_asked.isValid() && m_asked.elapsed() < 600; }
    void markLaunchOver();
    // While a press of Play from the new window is under way the run says how it ends (it can end
    // before the launch task exists), and what each step before the launch task is doing.
    void setDriven(bool driven) { m_driven = driven; }
    // progress: 0 to 1, -1 for nothing to measure, -2 to keep what there was; empty text keeps the words.
    void setPlayStage(const QString& stage, double progress);
    // how: "failed" or "cancelled".
    void playEnded(const QString& how, const QString& detail, const QString& fix, const QString& fixLabel);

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
    void closingChanged();
    void asideStateChanged();
    void progressChanged();
    void launchEndChanged();
    void sizeChanged();

   private:
    void endLaunch(const QString& how, const QString& detail, const QString& fix = QString(), const QString& fixLabel = QString());
    void attachLaunchTask(LaunchTask* task);
    void setActivity(bool busy, bool gameUp);
    void applyDetails(const Store::Details& details);
    void refreshCoverColor();
    void refreshPackCover();
    QString chosenArt() const;
    QString chosenFile() const;
    // The picture the instance has, if any, and whether it can fill a card.
    struct Art {
        enum Kind { None, File, Shot, Pack };
        Kind kind = None;
        QUrl url;
        QSize size;
        bool fills = false;
    };
    Art art() const;
    const Poster::Colors& poster() const;
    void coverMoved();

    QPointer<MinecraftInstance> m_instance;
    Library* m_library;
    QString m_id;
    Store::Details m_details;
    double m_created = 0;
    bool m_busy = false;
    bool m_closing = false;
    QString m_asideState;
    bool m_gameUp = false;
    bool m_fetching = false;
    double m_progress = 0;
    QString m_stage;
    QString m_launchEnd;
    QElapsedTimer m_asked;
    QString m_launchEndDetail;
    QString m_launchEndFix;
    QString m_launchEndFixLabel;
    bool m_driven = false;
    // Counts the ends said, so an old timer does not clear a newer one.
    int m_endTurn = 0;
    // The game came up during this launch: a failure after that is a crash, not a start that failed.
    bool m_reachedGame = false;
    int m_iconRevision = 0;
    int m_contentMods = -1;
    qint64 m_contentStamp = 0;
    PackArt::Answer m_pack;
    // Worked out when first asked for, and again after the cover changes.
    mutable bool m_posterKnown = false;
    mutable Poster::Colors m_poster;
    QString m_shownName;
    QString m_shownIcon;
    // Set once the facts have been read, or came from the cache.
    bool m_ready = false;
    // Average colour of a cover the person picked from disk, worked out off the GUI thread.
    QString m_customColorPath;
    QColor m_customColor;
    QSize m_customSize;
    QList<QColor> m_customSwatches;
    bool m_scanning = false;
    bool m_rescan = false;
};

}  // namespace Portal
