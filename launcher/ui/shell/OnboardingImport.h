// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QFutureWatcher>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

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
    Q_PROPERTY(double bytes READ bytes CONSTANT)
    Q_PROPERTY(bool selected READ selected WRITE setSelected NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)  // "", waiting, copying, done, failed
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

   public:
    explicit ImportCandidateItem(Onboarding::ImportCandidate data, QObject* parent = nullptr) : QObject(parent), m_data(std::move(data)) {}

    QString name() const { return m_data.found.name; }
    QString mcVersion() const { return m_data.found.mcVersion; }
    QString loader() const { return m_data.loader; }
    double bytes() const { return static_cast<double>(m_data.bytes); }
    bool selected() const { return m_selected; }
    QString status() const { return m_status; }
    double progress() const { return m_progress; }
    QString error() const { return m_error; }

    const Onboarding::ImportCandidate& data() const { return m_data; }
    void setSelected(bool on);
    void setState(const QString& status, double progress = 0, const QString& error = QString());

   signals:
    void changed();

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
    Q_PROPERTY(QColor tint READ tint CONSTANT)
    Q_PROPERTY(QVariantList instances READ instances CONSTANT)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
    Q_PROPERTY(double selectedBytes READ selectedBytes NOTIFY changed)
    Q_PROPERTY(double totalBytes READ totalBytes CONSTANT)
    Q_PROPERTY(int doneCount READ doneCount NOTIFY changed)

   public:
    ImportLauncherItem(const Onboarding::ImportGroup& group, QObject* parent = nullptr);

    QString launcherId() const { return m_id; }
    QString name() const { return m_name; }
    QString folder() const { return m_folder; }
    QColor tint() const { return m_tint; }
    QVariantList instances() const;
    int selectedCount() const;
    double selectedBytes() const;
    double totalBytes() const;
    int doneCount() const;

    const QList<ImportCandidateItem*>& items() const { return m_items; }

   signals:
    void changed();

   private:
    QString m_id;
    QString m_name;
    QString m_folder;
    QColor m_tint;
    QList<ImportCandidateItem*> m_items;
};

// Finds the instances other launchers keep on this PC and brings chosen ones
// into the library, one after another, with a state per instance. Looking
// only reads; the other launchers' folders are never written to.
class OnboardingImport : public QObject {
    Q_OBJECT

   public:
    explicit OnboardingImport(QObject* parent = nullptr);

    QVariantList launchers() const { return m_launcherList; }
    QStringList notFound() const { return m_notFound; }
    int candidateCount() const;
    int selectedCount() const;
    double selectedBytes() const;
    double copyBytes() const;
    double freeBytes() const { return static_cast<double>(m_freeBytes); }
    QString state() const { return m_state; }
    double progress() const { return m_progress; }
    QString current() const { return m_current; }
    QVariant result() const { return m_result; }
    bool scanning() const { return m_scanning; }
    bool linkAvailable() const;
    bool linkShared() const { return m_linkShared; }
    void setLinkShared(bool on);

    // Looks again, off the interface thread. Does nothing while an import runs.
    void scan();
    // Adds a folder to look in (a launcher data folder, an instances folder or one instance) and looks again.
    void lookIn(const QString& folder);
    void setLauncherSelected(QObject* launcher, bool on);
    void start();
    void cancel();
    // Back to nothing chosen and nothing done, before a new look.
    void reset();

    // Where the other launchers are looked for. In a scripted run this is
    // only what PORTAL_IMPORT_ROOTS names (a list of folders), so the owner's
    // real launchers are never touched; without it nothing is looked at.
    static bool scriptedScan();
    static QStringList overrideRoots();

   signals:
    void changed();
    void progressChanged();

   private:
    struct Scanned {
        QList<Onboarding::ImportGroup> groups;
        qint64 freeBytes = 0;
    };
    static Scanned scanNow(const QStringList& extras, const QStringList& own, const QString& instanceDir, bool defaults, const QStringList& roots);

    void adopt(const Scanned& scanned);
    void next();
    void finishRun();
    void touch();
    ImportCandidateItem* itemAt(int index) const;

    QList<ImportLauncherItem*> m_launchers;
    QVariantList m_launcherList;
    QStringList m_notFound;
    qint64 m_freeBytes = 0;
    QString m_state = QStringLiteral("idle");  // idle, running, done
    double m_progress = 0;
    QString m_current;
    QVariant m_result;
    bool m_scanning = false;
    bool m_linkShared = false;
    bool m_rescan = false;
    QFutureWatcher<Scanned> m_watcher;

    // The run in progress.
    QList<ImportCandidateItem*> m_queue;
    int m_at = 0;
    double m_totalBytes = 0;
    double m_doneBytes = 0;
    qint64 m_stored = 0;
    qint64 m_linked = 0;
    QPointer<Task> m_task;
    QPointer<LauncherImportTask> m_importTask;
    bool m_cancelling = false;
};

}  // namespace Portal
