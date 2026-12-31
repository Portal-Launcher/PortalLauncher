// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "portalsettings/SettingsInherit.h"

class BaseInstance;

namespace Portal {

class InstanceItem;
class InstanceComponents;

// The per-instance settings the page shows. Writing one saves it at once.
//
// Most of them start from the launcher's own value: the launcher's settings
// are defaults, and an instance can set its own on top. `values` holds what
// the instance uses right now, `inherited` what the launcher would give it,
// and `own` says which keys the instance has set for itself. Putting a key
// back with resetOwn makes it follow the launcher again. The keys and their
// stored ids are the table in portalsettings/SettingsCatalog.
//
// A few settings need more than one stored value, and have a property of
// their own below. Rows that have nothing behind them in the launcher are not
// here: the page asks has() before it draws them.
class InstanceSettings : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QVariantMap values READ values NOTIFY changed)
    Q_PROPERTY(QVariantMap inherited READ inherited NOTIFY changed)
    Q_PROPERTY(QVariantMap own READ own NOTIFY changed)
    // { key: "basic" | "advanced" }
    Q_PROPERTY(QVariantMap levels READ levels CONSTANT)

    Q_PROPERTY(QString notes READ notes WRITE setNotes NOTIFY changed)
    Q_PROPERTY(int memoryMb READ memoryMb WRITE setMemoryMb NOTIFY changed)
    Q_PROPERTY(int memoryDefaultMb READ memoryDefaultMb NOTIFY changed)
    Q_PROPERTY(int memoryRecommendedMb READ memoryRecommendedMb NOTIFY changed)
    Q_PROPERTY(int memoryFloorMb READ memoryFloorMb CONSTANT)
    Q_PROPERTY(int memoryCeilingMb READ memoryCeilingMb CONSTANT)
    Q_PROPERTY(int systemMemoryMb READ systemMemoryMb CONSTANT)
    // The instance picks its Java by hand instead of leaving it to the launcher's setting.
    Q_PROPERTY(bool javaManaged READ javaManaged WRITE setJavaManaged NOTIFY changed)
    Q_PROPERTY(QString javaManagedVersion READ javaManagedVersion NOTIFY changed)
    // What the launcher's own Java setting comes to, in a few words.
    Q_PROPERTY(QString javaDefaultText READ javaDefaultText NOTIFY changed)
    Q_PROPERTY(QString javaPath READ javaPath WRITE setJavaPath NOTIFY changed)
    Q_PROPERTY(QVariantList javaInstalls READ javaInstalls NOTIFY javaInstallsChanged)
    // The PC is being searched for Java (the list above is not whole yet), and the Java this instance
    // is set to is not where it was (deleted, or on a drive that is not there).
    Q_PROPERTY(bool javaScanning READ javaScanning NOTIFY javaInstallsChanged)
    Q_PROPERTY(bool javaMissing READ javaMissing NOTIFY changed)
    Q_PROPERTY(bool fullscreen READ fullscreen WRITE setFullscreen NOTIFY changed)
    Q_PROPERTY(int windowWidth READ windowWidth WRITE setWindowWidth NOTIFY changed)
    Q_PROPERTY(int windowHeight READ windowHeight WRITE setWindowHeight NOTIFY changed)
    Q_PROPERTY(bool boostFrames READ boostFrames WRITE setBoostFrames NOTIFY changed)
    // Portal Runtime's master switch as this instance sees it: its own choice, or the launcher's.
    Q_PROPERTY(bool boost READ boost WRITE setBoost NOTIFY changed)
    Q_PROPERTY(bool boostDefault READ boostDefault NOTIFY changed)
    Q_PROPERTY(bool boostOwn READ boostOwn NOTIFY changed)
    // The runtime has no switches for these two; they are false so the page can read them without a branch.
    Q_PROPERTY(bool boostStartup READ no CONSTANT)
    Q_PROPERTY(bool boostMemory READ no CONSTANT)
    // The game log window: never, crash or always. `consoleModeDefault` is the launcher's.
    Q_PROPERTY(QString consoleMode READ consoleMode WRITE setConsoleMode NOTIFY changed)
    Q_PROPERTY(QString consoleModeDefault READ consoleModeDefault NOTIFY changed)
    // Where Play goes once the game is up: "" for the title screen, "world" or "server".
    Q_PROPERTY(QString joinKind READ joinKind WRITE setJoinKind NOTIFY changed)
    Q_PROPERTY(QString preLaunchCommand READ preLaunchCommand WRITE setPreLaunchCommand NOTIFY changed)
    Q_PROPERTY(QString wrapperCommand READ wrapperCommand WRITE setWrapperCommand NOTIFY changed)
    Q_PROPERTY(QString postExitCommand READ postExitCommand WRITE setPostExitCommand NOTIFY changed)
    Q_PROPERTY(QString jvmArgs READ jvmArgs WRITE setJvmArgs NOTIFY changed)
    Q_PROPERTY(QString jvmArgsDefault READ jvmArgsDefault NOTIFY changed)
    Q_PROPERTY(int minMemoryMb READ minMemoryMb WRITE setMinMemoryMb NOTIFY changed)
    Q_PROPERTY(bool skipJavaCheck READ skipJavaCheck WRITE setSkipJavaCheck NOTIFY changed)
    // [{ name, value }], by name. `environmentDefault` is what every instance gets from the launcher.
    Q_PROPERTY(QVariantList environment READ environment NOTIFY changed)
    Q_PROPERTY(QVariantList environmentDefault READ environmentDefault NOTIFY changed)
    Q_PROPERTY(bool backupOnLaunch READ backupOnLaunch WRITE setBackupOnLaunch NOTIFY changed)
    Q_PROPERTY(int backupKeep READ backupKeep WRITE setBackupKeep NOTIFY changed)
    // The kinds of settings this instance is left out of by settings sync, { key: true }. Kept by SettingsSync.
    Q_PROPERTY(QVariantMap syncOptOut READ syncOptOut NOTIFY syncOptOutChanged)
    // What the instance is put together from. See InstanceComponents.
    Q_PROPERTY(QObject* components READ components CONSTANT)

   public:
    explicit InstanceSettings(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);

    QVariantMap values() const;
    QVariantMap inherited() const;
    QVariantMap own() const;
    QVariantMap levels() const;
    // Sets one key of the table for this instance. A value the setting cannot take is dropped.
    Q_INVOKABLE void set(const QString& key, const QVariant& value);
    // Makes these keys follow the launcher again. Also takes "java", "boost" and "environment".
    Q_INVOKABLE void resetOwn(const QStringList& keys);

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
    QString javaDefaultText() const;
    QString javaPath() const;
    void setJavaPath(const QString& path);
    QVariantList javaInstalls();
    bool javaScanning() const;
    bool javaMissing() const;
    bool fullscreen() const;
    void setFullscreen(bool on);
    int windowWidth() const;
    void setWindowWidth(int width);
    int windowHeight() const;
    void setWindowHeight(int height);
    bool no() const { return false; }
    bool boost() const;
    void setBoost(bool on);
    // The same for an instance whose page is not open.
    static void leaveBoostOff(BaseInstance* instance);
    bool boostDefault() const;
    bool boostOwn() const;
    // Asks for the faster of two graphics chips for this instance. False when that is what it does already.
    bool useFastChip();
    void leaveChip();
    bool boostFrames() const;
    void setBoostFrames(bool on);
    QString consoleMode() const;
    void setConsoleMode(const QString& mode);
    QString consoleModeDefault() const;
    QString joinKind() const;
    void setJoinKind(const QString& kind);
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
    QVariantList environmentDefault() const;
    // Sets one variable for the game; an empty name does nothing. Returns what is wrong with the name, or nothing.
    Q_INVOKABLE QString setEnvironment(const QString& name, const QString& value);
    Q_INVOKABLE void removeEnvironment(const QString& name);
    bool backupOnLaunch() const;
    void setBackupOnLaunch(bool on);
    int backupKeep() const;
    void setBackupKeep(int keep);
    QObject* components() const;

    QVariantMap syncOptOut() const;
    Q_INVOKABLE void setSyncOptOut(const QString& key, bool out);

    // The system picker for a Java program; the instance uses what is picked.
    Q_INVOKABLE void browseJava();
    // The system picker for the folder that holds data packs for every world.
    Q_INVOKABLE void browseDataPacks();

    // True for the settings that are real in this launcher.
    Q_INVOKABLE bool has(const QString& name) const;
    // Reads the instance's settings again, after something other than this object changed them.
    void reread() { touch(); }

    // Pure helpers, kept apart so they can be tested.
    static int recommendedFor(int modCount, int systemMb);
    static int ceilingFor(int systemMb);
    // What is wrong with a variable's name, in plain words; nothing when it is fine.
    static QString environmentNameProblem(const QString& name);
    static QString environmentValueProblem(const QString& value);
    // The stored form (a JSON object in a string) with one variable set, or taken out when `value` is null.
    static QString environmentWith(const QString& stored, const QString& name, const QString& value);
    static QVariantList environmentList(const QString& stored);
    // never, crash or always, from the launcher's two switches, and back.
    static QString consoleModeOf(bool always, bool onError);

   signals:
    void instanceChanged();
    void changed();
    void javaInstallsChanged();
    void syncOptOutChanged();

   private:
    BaseInstance* base() const;
    PortalSettings::InheritStore store() const;
    void chooseJava(const QString& path);
    // Sets one stored id for this instance, through its gate when it has one.
    void putOwn(const QString& id, const QVariant& value);
    QVariant stored(const QString& id) const;
    void touch();

    QPointer<InstanceItem> m_item;
    InstanceComponents* m_components;
    QVariantList m_javaInstalls;
    bool m_javaAsked = false;
    mutable QVariantMap m_values;
    mutable QVariantMap m_inherited;
    mutable QVariantMap m_own;
    mutable bool m_fresh = false;
};

}  // namespace Portal
