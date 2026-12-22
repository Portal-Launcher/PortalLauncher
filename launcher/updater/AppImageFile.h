// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

// Puts a new version in the place of an AppImage. The new one is made in a copy beside it, and only a finished and
// checked copy takes the AppImage's name, in one step: whatever goes wrong before that, the AppImage is as it was.
class AppImageFile : public QObject {
    Q_OBJECT
   public:
    enum class End {
        Done,
        Cancelled,
        NoPlace,      // the folder, or the disk, would not take the copy
        NotFetched,   // the tool failed
        NotTheSame,   // what came is not what the release says
    };
    Q_ENUM(End)

    // `tool` is appimageupdatetool, itself an AppImage. `parts` is where the release's .zsync file is, `sha256` what the
    // whole new AppImage must be (lower case hex).
    AppImageFile(const QString& appImage, const QString& tool, const QString& parts, const QString& sha256, QObject* parent = nullptr);
    ~AppImageFile() override;

    // `ended` follows, always once and never before this returns.
    void start();
    void cancel();

    QString said() const { return QString::fromUtf8(m_said.right(4000)); }

    // This program's surroundings without what an AppImage put there for itself
    static QProcessEnvironment cleanEnvironment();

   signals:
    void progress(int percent);
    void ended(AppImageFile::End how);

   private:
    void finish(End how);
    void killTool();
    void toolEnded();

    QString m_image;
    QString m_copy;
    QString m_tool;
    QString m_parts;
    QString m_sha256;
    // The tool unpacks itself here. Its usual place has a name that anybody on this computer can guess.
    QTemporaryDir m_unpacked;
    QProcess m_process;
    QByteArray m_said;
    bool m_cancelled = false;
    bool m_over = false;
};
