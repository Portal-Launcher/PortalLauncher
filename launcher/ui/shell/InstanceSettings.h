// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class BaseInstance;

namespace Portal {

class InstanceItem;

// The per-instance settings the page shows. Writing a property saves it at
// once. Rows that have nothing behind them in the launcher (runtime boost,
// settings sync) are not here: the page asks has() before it draws them.
class InstanceSettings : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QString notes READ notes WRITE setNotes NOTIFY changed)
    Q_PROPERTY(int memoryMb READ memoryMb WRITE setMemoryMb NOTIFY changed)
    Q_PROPERTY(int memoryDefaultMb READ memoryDefaultMb NOTIFY changed)
    Q_PROPERTY(int memoryRecommendedMb READ memoryRecommendedMb NOTIFY changed)
    Q_PROPERTY(int memoryFloorMb READ memoryFloorMb CONSTANT)
    Q_PROPERTY(int memoryCeilingMb READ memoryCeilingMb CONSTANT)
    Q_PROPERTY(int systemMemoryMb READ systemMemoryMb CONSTANT)
    Q_PROPERTY(bool javaManaged READ javaManaged WRITE setJavaManaged NOTIFY changed)
    Q_PROPERTY(QString javaManagedVersion READ javaManagedVersion NOTIFY changed)
    Q_PROPERTY(QString javaPath READ javaPath WRITE setJavaPath NOTIFY changed)
    Q_PROPERTY(QVariantList javaInstalls READ javaInstalls NOTIFY javaInstallsChanged)
    Q_PROPERTY(bool fullscreen READ fullscreen WRITE setFullscreen NOTIFY changed)
    Q_PROPERTY(int windowWidth READ windowWidth WRITE setWindowWidth NOTIFY changed)
    Q_PROPERTY(int windowHeight READ windowHeight WRITE setWindowHeight NOTIFY changed)
    Q_PROPERTY(bool boostFrames READ boostFrames WRITE setBoostFrames NOTIFY changed)
    // Portal Runtime's master switch as this instance sees it: its own choice, or the launcher's.
    Q_PROPERTY(bool boost READ boost WRITE setBoost NOTIFY changed)
    // The runtime has no switches for these two; they are false so the page can read them without a branch.
    Q_PROPERTY(bool boostStartup READ no CONSTANT)
    Q_PROPERTY(bool boostMemory READ no CONSTANT)
    Q_PROPERTY(QString preLaunchCommand READ preLaunchCommand WRITE setPreLaunchCommand NOTIFY changed)
    Q_PROPERTY(QString wrapperCommand READ wrapperCommand WRITE setWrapperCommand NOTIFY changed)
    Q_PROPERTY(QString postExitCommand READ postExitCommand WRITE setPostExitCommand NOTIFY changed)
    // Advanced: extra arguments for Java, the least memory it starts with, and variables set for the game.
    Q_PROPERTY(QString jvmArgs READ jvmArgs WRITE setJvmArgs NOTIFY changed)
    Q_PROPERTY(QString jvmArgsDefault READ jvmArgsDefault NOTIFY changed)
    Q_PROPERTY(int minMemoryMb READ minMemoryMb WRITE setMinMemoryMb NOTIFY changed)
    Q_PROPERTY(bool skipJavaCheck READ skipJavaCheck WRITE setSkipJavaCheck NOTIFY changed)
    // [{ name, value }], by name.
    Q_PROPERTY(QVariantList environment READ environment NOTIFY changed)
    Q_PROPERTY(bool backupOnLaunch READ backupOnLaunch WRITE setBackupOnLaunch NOTIFY changed)
    Q_PROPERTY(int backupKeep READ backupKeep WRITE setBackupKeep NOTIFY changed)
    // The kinds of settings this instance is left out of by settings sync, { key: true }. Kept by SettingsSync.
    Q_PROPERTY(QVariantMap syncOptOut READ syncOptOut NOTIFY syncOptOutChanged)

   public:
    explicit InstanceSettings(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);

    QString notes() const;
    void setNotes(const QString& notes);
    int memoryMb() const;
    void setMemoryMb(int mb);
    int memoryDefaultMb() const;
    int memoryRecommendedMb() const;
    int memoryFloorMb() const { return 2048; }
    int memoryCeilingMb() const;
    int systemMemoryMb() const;
    bool javaManaged() const;
    void setJavaManaged(bool on);
    QString javaManagedVersion() const;
    QString javaPath() const;
    void setJavaPath(const QString& path);
    QVariantList javaInstalls();
    bool fullscreen() const;
    void setFullscreen(bool on);
    int windowWidth() const;
    void setWindowWidth(int width);
    int windowHeight() const;
    void setWindowHeight(int height);
    bool no() const { return false; }
    bool boost() const;
    void setBoost(bool on);
    bool boostFrames() const;
    void setBoostFrames(bool on);
    QString preLaunchCommand() const;
    void setPreLaunchCommand(const QString& command);
    QString wrapperCommand() const;
    void setWrapperCommand(const QString& command);
    QString postExitCommand() const;
    void setPostExitCommand(const QString& command);
    QString jvmArgs() const;
    void setJvmArgs(const QString& args);
    // What the launcher-wide setting gives an instance that has none of its own.
    QString jvmArgsDefault() const;
    int minMemoryMb() const;
    void setMinMemoryMb(int mb);
    bool skipJavaCheck() const;
    void setSkipJavaCheck(bool on);
    QVariantList environment() const;
    // Sets one variable for the game; an empty name does nothing. Returns what is wrong with the name, or nothing.
    Q_INVOKABLE QString setEnvironment(const QString& name, const QString& value);
    Q_INVOKABLE void removeEnvironment(const QString& name);
    bool backupOnLaunch() const;
    void setBackupOnLaunch(bool on);
    int backupKeep() const;
    void setBackupKeep(int keep);

    Q_INVOKABLE QString changeVersions(const QString& game, const QString& loader, const QString& version);
    QVariantMap syncOptOut() const;
    Q_INVOKABLE void setSyncOptOut(const QString& key, bool out);

    // True for the settings that are real in this launcher.
    Q_INVOKABLE bool has(const QString& name) const;

    // Pure helpers, kept apart so they can be tested.
    static int recommendedFor(int modCount, int systemMb);
    static int ceilingFor(int systemMb);
    // What is wrong with a variable's name, in plain words; nothing when it is fine.
    static QString environmentNameProblem(const QString& name);
    // The stored form (a JSON object in a string) with one variable set, or taken out when `value` is null.
    static QString environmentWith(const QString& stored, const QString& name, const QString& value);
    static QVariantList environmentList(const QString& stored);

   signals:
    void instanceChanged();
    void changed();
    void javaInstallsChanged();
    void syncOptOutChanged();

   private:
    BaseInstance* base() const;
    void put(const QString& key, const QVariant& value);

    QPointer<InstanceItem> m_item;
    QVariantList m_javaInstalls;
    bool m_javaAsked = false;
};

}  // namespace Portal
