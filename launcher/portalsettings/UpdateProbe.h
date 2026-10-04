// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>

namespace PortalSettings {

// The answer of the updater program to "is there something newer".
struct UpdateAnswer {
    enum class Kind { Current, Available, Failed };

    Kind kind = Kind::Failed;
    QString versionName;
    QString versionTag;
    QString notes;
    QString error;
};

// Reads what the updater program prints for --check-only: exit code 0 means up
// to date, 100 an update (three header lines, then the release notes), 1 an error.
UpdateAnswer parseUpdateAnswer(int exitCode, const QByteArray& standardOutput, const QByteArray& standardError);

// Runs the updater program in the background, without any window, and says what it found.
class UpdateProbe : public QObject {
    Q_OBJECT

   public:
    explicit UpdateProbe(QObject* parent = nullptr);
    ~UpdateProbe() override;

    bool running() const { return m_process != nullptr; }

    // `program` is the updater executable; `dataDir` is the launcher's data folder it reads.
    void start(const QString& program, const QString& dataDir, bool beta, int timeoutMs = 60000);

   signals:
    void finished(const PortalSettings::UpdateAnswer& answer);

   private:
    void done(const UpdateAnswer& answer);

    QPointer<QProcess> m_process;
    bool m_timedOut = false;
};

}  // namespace PortalSettings

Q_DECLARE_METATYPE(PortalSettings::UpdateAnswer)
