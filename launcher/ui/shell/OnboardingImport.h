// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QFutureWatcher>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "ShellNull.h"
#include "modplatform/import_launchers/LauncherImportTask.h"
#include "onboarding/ImportSources.h"
#include "tasks/Task.h"

namespace Portal {

// One instance found in another launcher, with the state of bringing it over.
class ImportCandidateItem : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString mcVersion READ mcVersion CONSTANT)
    Q_PROPERTY(QString loader READ loader CONSTANT)
    // A modpack Portal can keep up to date, with the hours played in it; 0 where that launcher does not say.
    Q_PROPERTY(bool pack READ pack CONSTANT)
    Q_PROPERTY(double playedSeconds READ playedSeconds CONSTANT)
    Q_PROPERTY(double bytes READ bytes CONSTANT)
    Q_PROPERTY(bool selected READ selected WRITE setSelected NOTIFY selectedChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)  // "", waiting, copying, done, failed
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)

   public:
    explicit ImportCandidateItem(Onboarding::ImportCandidate data, QObject* parent = nullptr)
        : QObject(parent),
          m_data(std::move(data)),
          m_selected(m_data.selected),
          m_status(m_data.done ? QStringLiteral("done") : QString())
    {}

    QString name() const { return m_data.found.name; }
    QString mcVersion() const { return m_data.found.mcVersion; }
    QString loader() const { return m_data.loader; }
    bool pack() const { return m_data.found.hasPack(); }
    double playedSeconds() const { return static_cast<double>(m_data.found.playedSeconds); }
    double bytes() const { return static_cast<double>(m_data.bytes); }
    bool selected() const { return m_selected; }
    QString status() const { return m_status; }
    double progress() const { return m_progress; }
    QString error() const { return m_error; }

    const Onboarding::ImportCandidate& data() const { return m_data; }
    // The same with its tick and whether it came in as they are now, for the next look to keep.
    Onboarding::ImportCandidate remembered() const;
    // The instance this became.
    void setMadeId(const QString& instanceId) { m_data.madeId = instanceId; }
    void setSelected(bool on);
    void setState(const QString& status, double progress = 0, const QString& error = QString());

   signals:
    void selectedChanged();
    void statusChanged();
    void progressChanged();

   private:
    Onboarding::ImportCandidate m_data;
    bool m_selected = true;
    QString m_status;
    double m_progress = 0;
    QString m_error;
};

// One launcher and the instances of it.
class ImportLauncherItem : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString launcherId READ launcherId CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString folder READ folder CONSTANT)
    // The folder on one line, the way a person reads it.
    Q_PROPERTY(QString place READ place CONSTANT)
    // The launcher's own icon, read from its program when that is on this PC; empty otherwise.
    Q_PROPERTY(QUrl mark READ mark CONSTANT)
    Q_PROPERTY(QColor tint READ tint CONSTANT)
    Q_PROPERTY(QVariantList instances READ instances CONSTANT)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
    Q_PROPERTY(double selectedBytes READ selectedBytes NOTIFY changed)
    Q_PROPERTY(double totalBytes READ totalBytes CONSTANT)
    // Of what was chosen, how many are in.
    Q_PROPERTY(int doneCount READ doneCount NOTIFY changed)
    // What can still be chosen, or was chosen for this run: all but what an earlier run brought in.
    Q_PROPERTY(int offeredCount READ offeredCount NOTIFY changed)

   public:
    ImportLauncherItem(const Onboarding::ImportGroup& group, QObject* parent = nullptr);

    QString launcherId() const { return m_id; }
    QString name() const { return m_name; }
    QString folder() const { return m_folder; }
    QString place() const { return m_place; }
    QUrl mark() const { return m_mark; }
    QColor tint() const { return m_tint; }
    QVariantList instances() const;
    int selectedCount() const;
    double selectedBytes() const;
    double totalBytes() const;
    int doneCount() const;
    int offeredCount() const;

    const QList<ImportCandidateItem*>& items() const { return m_items; }

   signals:
    void changed();

   private:
    QString m_id;
    QString m_name;
    QString m_folder;
    QString m_place;
    QUrl m_mark;
    QColor m_tint;
    QList<ImportCandidateItem*> m_items;
};

// Finds the instances other launchers keep on this PC and brings chosen ones
// into the library, one after another, with a state per instance. Looking
// only reads; the other launchers' folders are never written to.
class OnboardingImport : public QObject {
    Q_OBJECT
    // The launchers only change when a look has finished, so the list in the
    // interface is not rebuilt while a copy reports its progress.
    Q_PROPERTY(QVariantList launchers READ launchers NOTIFY launchersChanged)
    Q_PROPERTY(QStringList notFound READ notFound NOTIFY launchersChanged)
    // The folder that was just looked in and holds nothing to import, the way a person reads it; empty otherwise.
    Q_PROPERTY(QString emptyFolder READ emptyFolder NOTIFY launchersChanged)
    Q_PROPERTY(int candidateCount READ candidateCount NOTIFY launchersChanged)
    Q_PROPERTY(double freeBytes READ freeBytes NOTIFY launchersChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY launchersChanged)
    // Some of what was found sits on the same drive as the library, so its mods and packs can be linked.
    Q_PROPERTY(bool linkAvailable READ linkAvailable NOTIFY launchersChanged)
    Q_PROPERTY(bool linkShared READ linkShared WRITE setLinkShared NOTIFY selectionChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(double selectedBytes READ selectedBytes NOTIFY selectionChanged)
    Q_PROPERTY(double copyBytes READ copyBytes NOTIFY selectionChanged)
    Q_PROPERTY(QString importState READ state NOTIFY stateChanged)  // idle, running, done
    Q_PROPERTY(QString importCurrent READ current NOTIFY stateChanged)
    // { imported, bytes, linked, stopped, failed: [{ name, reason }] } once a run has ended, else null
    Q_PROPERTY(QVariant importResult READ result NOTIFY stateChanged)
    Q_PROPERTY(double importProgress READ progress NOTIFY progressChanged)

   public:
    explicit OnboardingImport(QObject* parent = nullptr);

    QVariantList launchers() const { return m_launcherList; }
    QStringList notFound() const { return m_notFound; }
    QString emptyFolder() const { return m_emptyFolder; }
    int candidateCount() const;
    int selectedCount() const;
    double selectedBytes() const;
    double copyBytes() const;
    double freeBytes() const { return static_cast<double>(m_freeBytes); }
    QString state() const { return m_state; }
    double progress() const { return m_progress; }
    QString current() const { return m_current; }
    QVariant result() const { return m_result; }
    // When the run that is going, or the last one, was asked for (ms since the epoch).
    qint64 startedAt() const { return m_startedAt; }
    bool scanning() const { return m_scanning; }
    bool linkAvailable() const;
    bool linkShared() const { return m_linkShared; }
    void setLinkShared(bool on);

    // Looks again, off the interface thread. Does nothing while an import runs.
    Q_INVOKABLE void scan();
    // Adds a folder to look in (a launcher data folder, an instances folder or one instance) and looks again.
    Q_INVOKABLE void lookIn(const QString& folder);
    // Asks for such a folder with the system's folder picker.
    Q_INVOKABLE void lookElsewhere();
    Q_INVOKABLE void setLauncherSelected(QObject* launcher, bool on);
    Q_INVOKABLE void importSelected();
    Q_INVOKABLE void cancelImport();
    // Forgets the last run's result, before the panel is shown again.
    void reset();

    // Where the other launchers are looked for. In a scripted run this is
    // only what PORTAL_IMPORT_ROOTS names (a list of folders), so the owner's
    // real launchers are never touched; without it nothing is looked at.
    static bool scriptedScan();
    static QStringList overrideRoots();

   signals:
    void launchersChanged();
    void selectionChanged();
    void stateChanged();
    void progressChanged();
    // A run ended with this many instances brought in.
    void imported(int count);

   private:
    struct Scanned {
        QList<Onboarding::ImportGroup> groups;
        qint64 freeBytes = 0;
        bool nothingThere = false;  // the folder the look was for held nothing
    };
    static Scanned scanNow(const QStringList& extras, const QStringList& own, const QString& instanceDir, bool defaults, const QStringList& roots,
                           const QString& lookedIn);

    void adopt(const Scanned& scanned);
    // After a run: what came in is ticked off, a failure may be tried again.
    void putBack();
    void next();
    void finishRun();
    ImportCandidateItem* itemAt(int index) const;

    QList<ImportLauncherItem*> m_launchers;
    QVariantList m_launcherList;
    QStringList m_notFound;
    QString m_lookFolder;   // the folder the look under way is for, when it is for one
    QString m_emptyFolder;
    qint64 m_freeBytes = 0;
    QString m_state = QStringLiteral("idle");  // idle, running, done
    double m_progress = 0;
    QString m_current;
    QVariant m_result = jsNull();
    bool m_scanning = false;
    bool m_linkShared = false;
    bool m_rescan = false;
    QFutureWatcher<Scanned> m_watcher;

    // The run in progress.
    QList<ImportCandidateItem*> m_queue;
    int m_at = 0;
    double m_totalBytes = 0;
    qint64 m_startedAt = 0;
    double m_doneBytes = 0;
    qint64 m_stored = 0;
    qint64 m_linked = 0;
    QPointer<Task> m_task;
    QPointer<LauncherImportTask> m_importTask;
    bool m_cancelling = false;
};

}  // namespace Portal
