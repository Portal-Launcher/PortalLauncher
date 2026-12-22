// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QVariant>
#include <QString>

#include <memory>

class QTimer;

namespace SelfUpdate {

// The update settings the installer and the launcher share (tools/dev/INSTALLER.md, "The update
// settings"): HKCU\Software\PortalLauncher\Update on Windows. There is one truth: a change made
// here, in the installer, or by hand in the registry shows everywhere at once, because the key is
// watched and `changed` is emitted whenever a value in it moves, whoever moved it.
class UpdateSettings : public QObject {
    Q_OBJECT

   public:
    using QObject::QObject;

    // Auto: 1, updates download in the background and go in when Portal closes. Default on.
    virtual bool autoUpdate() const = 0;
    virtual void setAutoUpdate(bool on) = 0;
    // Whether Auto was ever written, by anybody: the old switch is moved over only while it was not.
    virtual bool autoWritten() const = 0;
    // "stable" or "beta".
    virtual QString channel() const = 0;
    virtual void setChannel(const QString& channel) = 0;
    // A version chosen on purpose. While it is set, Portal does not update itself.
    virtual QString pinned() const = 0;
    virtual void setPinned(const QString& version) = 0;
    // Unix seconds of the last check, by the launcher or the installer.
    virtual qint64 lastCheck() const = 0;
    virtual void setLastCheck(qint64 seconds) = 0;

   signals:
    void changed();
};

// Kept in memory only: for tests, and as what a build without a registry falls back to.
class MemoryUpdateSettings : public UpdateSettings {
   public:
    using UpdateSettings::UpdateSettings;

    bool autoUpdate() const override { return m_auto; }
    void setAutoUpdate(bool on) override;
    bool autoWritten() const override { return m_autoWritten; }
    QString channel() const override { return m_channel; }
    void setChannel(const QString& channel) override;
    QString pinned() const override { return m_pinned; }
    void setPinned(const QString& version) override;
    qint64 lastCheck() const override { return m_lastCheck; }
    void setLastCheck(qint64 seconds) override;

    // As if the installer changed it while the launcher runs.
    void changeFromOutside(bool autoOn, const QString& channel, const QString& pinned);

   private:
    bool m_auto = true;
    bool m_autoWritten = false;
    QString m_channel = QStringLiteral("stable");
    QString m_pinned;
    qint64 m_lastCheck = 0;
};

// In a file, for the systems without a registry: what was chosen, and when Portal last looked, are still there at the next
// start. The file is the updater's own (portallauncher_update.cfg), where these have a group to themselves.
class FileUpdateSettings : public MemoryUpdateSettings {
   public:
    explicit FileUpdateSettings(QString file, QObject* parent = nullptr);

    void setAutoUpdate(bool on) override;
    void setChannel(const QString& channel) override;
    void setPinned(const QString& version) override;
    void setLastCheck(qint64 seconds) override;

   private:
    void keep(const QString& key, const QVariant& value) const;

    QString m_file;
};

#ifdef Q_OS_WIN
// The registry key itself, read once and then again whenever Windows says it changed
// (RegNotifyChangeKeyValue). `subKey` is under HKEY_CURRENT_USER; a scripted run and the
// tests use a key of their own, never the real one.
class RegistryUpdateSettings : public UpdateSettings {
   public:
    static QString defaultKey() { return QStringLiteral("Software\\PortalLauncher\\Update"); }

    explicit RegistryUpdateSettings(const QString& subKey = defaultKey(), QObject* parent = nullptr);
    ~RegistryUpdateSettings() override;

    bool autoUpdate() const override { return m_values.autoOn; }
    void setAutoUpdate(bool on) override;
    bool autoWritten() const override { return m_values.autoWritten; }
    QString channel() const override { return m_values.channel; }
    void setChannel(const QString& channel) override;
    QString pinned() const override { return m_values.pinned; }
    void setPinned(const QString& version) override;
    qint64 lastCheck() const override { return m_values.lastCheck; }
    void setLastCheck(qint64 seconds) override;

    QString subKey() const { return m_subKey; }
    // Whether Windows is telling this object about changes made elsewhere.
    bool watching() const { return m_watch != nullptr; }

   private:
    struct Values {
        bool autoOn = true;
        bool autoWritten = false;
        QString channel = QStringLiteral("stable");
        QString pinned;
        qint64 lastCheck = 0;
        bool operator==(const Values&) const = default;
    };

    Values read() const;
    void reread();
    void arm();
    bool open();
    bool wrote(long status);
    bool writeDword(const wchar_t* name, quint32 value);
    bool writeQword(const wchar_t* name, quint64 value);
    bool writeString(const wchar_t* name, const QString& value);
    bool removeValue(const wchar_t* name);

    QString m_subKey;
    Values m_values;
    // The key opened for watching, the event Windows sets and what hears it.
    void* m_key = nullptr;
    void* m_event = nullptr;
    QObject* m_watch = nullptr;
    QTimer* m_lookAgain = nullptr;
};
#endif

// The store this platform has: the registry on Windows, `file` elsewhere, and memory where there is no file either.
std::unique_ptr<UpdateSettings> makeUpdateSettings(const QString& subKey = QString(), const QString& file = QString());

// The launcher's own "Check for updates by itself" switch, kept by the old updater in
// <data>/portallauncher_update.cfg as auto_check, becomes Auto once: only while nobody has
// written Auto yet, and only the first time. A launcher that was on the beta channel brings that
// along the same way. Returns whether anything was moved.
bool moveOldSwitch(UpdateSettings& settings, const QString& oldConfigFile, bool wasBeta);

}  // namespace SelfUpdate
