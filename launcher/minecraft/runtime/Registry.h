// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  The per-user registry, as little of it as GpuPreference needs, behind an
 *  interface. Tests only ever see MemoryRegistry; WindowsUserRegistry is the
 *  one that touches HKEY_CURRENT_USER for real and is built for the launcher.
 */
#pragma once

#include <QMap>
#include <QString>

#include <optional>

namespace Runtime {

class RegistryAccess {
   public:
    virtual ~RegistryAccess() = default;

    /** A string value under HKEY_CURRENT_USER\<subKey>, nullopt when the key or the value is missing. */
    virtual std::optional<QString> readString(const QString& subKey, const QString& valueName) = 0;
    virtual bool writeString(const QString& subKey, const QString& valueName, const QString& data, QString* error = nullptr) = 0;
    /** True when the value is gone afterwards, which includes it never having existed. */
    virtual bool removeValue(const QString& subKey, const QString& valueName, QString* error = nullptr) = 0;
};

/** Values in a map. Counts what was asked of it so tests can check that nothing extra happened. */
class MemoryRegistry : public RegistryAccess {
   public:
    std::optional<QString> readString(const QString& subKey, const QString& valueName) override;
    bool writeString(const QString& subKey, const QString& valueName, const QString& data, QString* error = nullptr) override;
    bool removeValue(const QString& subKey, const QString& valueName, QString* error = nullptr) override;

    /** Sets a value without counting it as a write, for arranging a test. */
    void preset(const QString& subKey, const QString& valueName, const QString& data);
    /** Makes the next write or remove fail, once. */
    void failNextChange() { m_failNext = true; }

    int reads() const { return m_reads; }
    int writes() const { return m_writes; }
    int removes() const { return m_removes; }
    int valueCount() const;

   private:
    // registry names are case insensitive, so everything is kept lower case
    static QString key(const QString& subKey, const QString& valueName);

    QMap<QString, QString> m_values;
    bool m_failNext = false;
    int m_reads = 0;
    int m_writes = 0;
    int m_removes = 0;
};

/** HKEY_CURRENT_USER for real. On other systems every call fails with an explanation. */
class WindowsUserRegistry : public RegistryAccess {
   public:
    std::optional<QString> readString(const QString& subKey, const QString& valueName) override;
    bool writeString(const QString& subKey, const QString& valueName, const QString& data, QString* error = nullptr) override;
    bool removeValue(const QString& subKey, const QString& valueName, QString* error = nullptr) override;
};

}  // namespace Runtime
