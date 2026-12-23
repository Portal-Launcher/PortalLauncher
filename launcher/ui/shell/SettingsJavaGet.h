// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

#include "java/JavaMetadata.h"
#include "notices/NoticeBook.h"
#include "tasks/Task.h"

namespace Portal {

class App;

// Downloading one particular Java by hand: pick who makes it and which version,
// and the newest build of that for this PC is fetched into the launcher's own
// Java folder, next to the ones it downloads by itself. The lists come from the
// launcher's metadata server, the same ones the automatic download reads.
class JavaGet : public QObject {
    Q_OBJECT
    // [{ value, label }] The makers on offer.
    Q_PROPERTY(QVariantList vendors READ vendors CONSTANT)
    Q_PROPERTY(QString vendor READ vendor WRITE setVendor NOTIFY changed)
    // [{ value, label, major }] The versions the chosen maker has for this PC, newest first.
    Q_PROPERTY(QVariantList majors READ majors NOTIFY changed)
    Q_PROPERTY(QString major READ major WRITE setMajor NOTIFY changed)
    // The exact build that would be downloaded ("21.0.8+9"), once it is known.
    Q_PROPERTY(QString build READ build NOTIFY changed)
    // True when a folder of that build is already in the Java folder.
    Q_PROPERTY(bool present READ present NOTIFY changed)
    // idle, listing, ready, downloading, done, failed. "failed" says why in `error`;
    // it is about the list when there is no build, and about the download when there is.
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // What the download is doing, and how far along it is (0..1, or -1 while that is not known).
    Q_PROPERTY(QString step READ step NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

   public:
    explicit JavaGet(QObject* parent = nullptr);
    ~JavaGet() override;

    // The one that belongs to a window, made the first time it is asked for.
    static JavaGet* of(QObject* window, App* app);

    QVariantList vendors() const;
    QString vendor() const { return m_vendor; }
    void setVendor(const QString& vendor);
    QVariantList majors() const { return m_majors; }
    QString major() const { return m_major; }
    void setMajor(const QString& major);
    QString build() const;
    bool present() const;
    QString state() const { return m_state; }
    QString error() const { return m_error; }
    QString step() const { return m_step; }
    double progress() const { return m_progress; }

    // Reads the lists (again). Called when the row is opened.
    Q_INVOKABLE void load();
    Q_INVOKABLE void download();
    Q_INVOKABLE void cancel();
    // Back to "ready" after a download ended, so another one can be picked.
    Q_INVOKABLE void acknowledge();

    // "java21" or "java-runtime-delta" as a number and a label. Public for the test.
    static int majorOf(const QString& id);
    static QString labelOf(const QString& id);
    // The newest of `all` built for `system` ("windows-x64"), or null.
    static Java::MetadataPtr newestFor(const QList<Java::MetadataPtr>& all, const QString& system);

   signals:
    void changed();
    void progressChanged();
    // A Java landed in the Java folder: the settings page reads its list again.
    void installed(const QString& name);

   private:
    void setState(const QString& state, const QString& error = QString());
    void listArrived(int run);
    void loadBuild();
    void buildArrived(int run);
    void finish(bool ok, const QString& reason);
    // How it ended, for the bell, without its words.
    Notices::Notice notice() const;

    QString m_vendor;
    QString m_major;
    QVariantList m_majors;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    QString m_step;
    qint64 m_since = 0;
    double m_progress = -1;
    // Counts requests, so an answer for a choice that has since changed is dropped.
    int m_run = 0;
    Java::MetadataPtr m_build;
    Task::Ptr m_listTask;
    Task::Ptr m_buildTask;
    Task::Ptr m_download;
    QString m_target;
};

}  // namespace Portal
