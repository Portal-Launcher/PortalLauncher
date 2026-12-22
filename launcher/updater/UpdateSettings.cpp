// SPDX-License-Identifier: GPL-3.0-only
#include "UpdateSettings.h"

#include <QFileInfo>
#include <QSettings>
#include <QTimer>

#ifdef Q_OS_WIN
#include <QWinEventNotifier>

#include <windows.h>
#endif

namespace SelfUpdate {

namespace {

QString cleanChannel(const QString& channel)
{
    return channel == QLatin1String("beta") ? QStringLiteral("beta") : QStringLiteral("stable");
}

}  // namespace

// ---- in memory

void MemoryUpdateSettings::setAutoUpdate(bool on)
{
    const bool moved = on != m_auto || !m_autoWritten;
    m_auto = on;
    m_autoWritten = true;
    if (moved)
        emit changed();
}

void MemoryUpdateSettings::setChannel(const QString& channel)
{
    const QString clean = cleanChannel(channel);
    if (clean == m_channel)
        return;
    m_channel = clean;
    emit changed();
}

void MemoryUpdateSettings::setPinned(const QString& version)
{
    if (version == m_pinned)
        return;
    m_pinned = version;
    emit changed();
}

void MemoryUpdateSettings::setLastCheck(qint64 seconds)
{
    if (seconds == m_lastCheck)
        return;
    m_lastCheck = seconds;
    emit changed();
}

void MemoryUpdateSettings::changeFromOutside(bool autoOn, const QString& channel, const QString& pinned)
{
    m_auto = autoOn;
    m_autoWritten = true;
    m_channel = cleanChannel(channel);
    m_pinned = pinned;
    emit changed();
}

// ---- in a file

FileUpdateSettings::FileUpdateSettings(QString file, QObject* parent) : MemoryUpdateSettings(parent), m_file(std::move(file))
{
    QSettings kept(m_file, QSettings::IniFormat);
    kept.beginGroup(QStringLiteral("choices"));
    if (kept.contains(QStringLiteral("auto")))
        MemoryUpdateSettings::setAutoUpdate(kept.value(QStringLiteral("auto")).toBool());
    MemoryUpdateSettings::setChannel(kept.value(QStringLiteral("channel")).toString());
    MemoryUpdateSettings::setPinned(kept.value(QStringLiteral("pinned")).toString());
    MemoryUpdateSettings::setLastCheck(kept.value(QStringLiteral("last_check")).toLongLong());
}

void FileUpdateSettings::keep(const QString& key, const QVariant& value) const
{
    QSettings kept(m_file, QSettings::IniFormat);
    kept.beginGroup(QStringLiteral("choices"));
    kept.setValue(key, value);
}

void FileUpdateSettings::setAutoUpdate(bool on)
{
    keep(QStringLiteral("auto"), on);
    MemoryUpdateSettings::setAutoUpdate(on);
}

void FileUpdateSettings::setChannel(const QString& channel)
{
    keep(QStringLiteral("channel"), cleanChannel(channel));
    MemoryUpdateSettings::setChannel(channel);
}

void FileUpdateSettings::setPinned(const QString& version)
{
    keep(QStringLiteral("pinned"), version);
    MemoryUpdateSettings::setPinned(version);
}

void FileUpdateSettings::setLastCheck(qint64 seconds)
{
    keep(QStringLiteral("last_check"), seconds);
    MemoryUpdateSettings::setLastCheck(seconds);
}

// ---- the registry

#ifdef Q_OS_WIN

namespace {

std::wstring wide(const QString& text)
{
    return text.toStdWString();
}

}  // namespace

RegistryUpdateSettings::RegistryUpdateSettings(const QString& subKey, QObject* parent) : UpdateSettings(parent), m_subKey(subKey)
{
    m_values = read();
    m_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_event)
        return;
    auto* notifier = new QWinEventNotifier(static_cast<HANDLE>(m_event), this);
    connect(notifier, &QWinEventNotifier::activated, this, [this] {
        arm();
        reread();
    });
    m_watch = notifier;
    // Watching never makes the key: one an uninstall took away stays away. Until it is there (the installer
    // makes it, and so does the first value written here), it is looked for now and then.
    m_lookAgain = new QTimer(this);
    m_lookAgain->setInterval(30 * 1000);
    connect(m_lookAgain, &QTimer::timeout, this, [this] {
        if (open())
            reread();
    });
    if (!open())
        m_lookAgain->start();
}

// Opens the key, if it is there, and asks Windows to tell about its next change.
bool RegistryUpdateSettings::open()
{
    if (m_key || !m_event)
        return m_key != nullptr;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, wide(m_subKey).c_str(), 0, KEY_NOTIFY | KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    m_key = key;
    m_lookAgain->stop();
    arm();
    return true;
}

RegistryUpdateSettings::~RegistryUpdateSettings()
{
    delete m_watch;
    m_watch = nullptr;
    if (m_key)
        RegCloseKey(static_cast<HKEY>(m_key));
    if (m_event)
        CloseHandle(static_cast<HANDLE>(m_event));
}

// Windows tells about one change only; it is asked again after every one. A key that was deleted
// no longer listens: it is opened again if it was made again, and looked for now and then if not.
void RegistryUpdateSettings::arm()
{
    if (!m_key || !m_event)
        return;
    DWORD filter = REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET;
#ifdef REG_NOTIFY_THREAD_AGNOSTIC
    filter |= REG_NOTIFY_THREAD_AGNOSTIC;
#endif
    if (RegNotifyChangeKeyValue(static_cast<HKEY>(m_key), FALSE, filter, static_cast<HANDLE>(m_event), TRUE) == ERROR_SUCCESS)
        return;
    RegCloseKey(static_cast<HKEY>(m_key));
    m_key = nullptr;
    if (!open())
        m_lookAgain->start();
}

RegistryUpdateSettings::Values RegistryUpdateSettings::read() const
{
    Values values;
    const std::wstring sub = wide(m_subKey);
    const auto number = [&sub](const wchar_t* name, quint64& out) {
        quint64 value = 0;
        DWORD size = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, sub.c_str(), name, RRF_RT_REG_DWORD | RRF_RT_REG_QWORD, nullptr, &value, &size) !=
            ERROR_SUCCESS)
            return false;
        out = size == sizeof(DWORD) ? static_cast<quint64>(static_cast<DWORD>(value)) : value;
        return true;
    };
    const auto text = [&sub](const wchar_t* name) {
        DWORD size = 0;
        if (RegGetValueW(HKEY_CURRENT_USER, sub.c_str(), name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS ||
            size < sizeof(wchar_t))
            return QString();
        std::wstring buffer(size / sizeof(wchar_t), L'\0');
        if (RegGetValueW(HKEY_CURRENT_USER, sub.c_str(), name, RRF_RT_REG_SZ, nullptr, buffer.data(), &size) != ERROR_SUCCESS)
            return QString();
        buffer.resize(wcsnlen(buffer.c_str(), buffer.size()));
        return QString::fromStdWString(buffer).trimmed();
    };
    quint64 autoOn = 1;
    values.autoWritten = number(L"Auto", autoOn);
    values.autoOn = !values.autoWritten || autoOn != 0;
    values.channel = cleanChannel(text(L"Channel"));
    values.pinned = text(L"Pinned");
    quint64 last = 0;
    if (number(L"LastCheck", last))
        values.lastCheck = static_cast<qint64>(last);
    return values;
}

void RegistryUpdateSettings::reread()
{
    const Values now = read();
    if (now == m_values)
        return;
    m_values = now;
    emit changed();
}

// A value written on purpose makes the key when it is not there: it is watched from then on.
bool RegistryUpdateSettings::wrote(long status)
{
    if (status != ERROR_SUCCESS)
        return false;
    open();
    return true;
}

bool RegistryUpdateSettings::writeDword(const wchar_t* name, quint32 value)
{
    const DWORD data = value;
    return wrote(RegSetKeyValueW(HKEY_CURRENT_USER, wide(m_subKey).c_str(), name, REG_DWORD, &data, sizeof(data)));
}

bool RegistryUpdateSettings::writeQword(const wchar_t* name, quint64 value)
{
    return wrote(RegSetKeyValueW(HKEY_CURRENT_USER, wide(m_subKey).c_str(), name, REG_QWORD, &value, sizeof(value)));
}

bool RegistryUpdateSettings::writeString(const wchar_t* name, const QString& value)
{
    const std::wstring data = wide(value);
    const DWORD bytes = static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t));
    return wrote(RegSetKeyValueW(HKEY_CURRENT_USER, wide(m_subKey).c_str(), name, REG_SZ, data.c_str(), bytes));
}

bool RegistryUpdateSettings::removeValue(const wchar_t* name)
{
    const LSTATUS status = RegDeleteKeyValueW(HKEY_CURRENT_USER, wide(m_subKey).c_str(), name);
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

// Each write says so at once; the watch then finds nothing new and stays quiet.
void RegistryUpdateSettings::setAutoUpdate(bool on)
{
    if (!writeDword(L"Auto", on ? 1 : 0))
        return;
    reread();
}

void RegistryUpdateSettings::setChannel(const QString& channel)
{
    if (!writeString(L"Channel", cleanChannel(channel)))
        return;
    reread();
}

void RegistryUpdateSettings::setPinned(const QString& version)
{
    if (!(version.isEmpty() ? removeValue(L"Pinned") : writeString(L"Pinned", version)))
        return;
    reread();
}

void RegistryUpdateSettings::setLastCheck(qint64 seconds)
{
    if (!writeQword(L"LastCheck", static_cast<quint64>(seconds)))
        return;
    reread();
}

#endif

std::unique_ptr<UpdateSettings> makeUpdateSettings(const QString& subKey, const QString& file)
{
#ifdef Q_OS_WIN
    Q_UNUSED(file)
    return std::make_unique<RegistryUpdateSettings>(subKey.isEmpty() ? RegistryUpdateSettings::defaultKey() : subKey);
#else
    Q_UNUSED(subKey)
    if (!file.isEmpty())
        return std::make_unique<FileUpdateSettings>(file);
    return std::make_unique<MemoryUpdateSettings>();
#endif
}

bool moveOldSwitch(UpdateSettings& settings, const QString& oldConfigFile, bool wasBeta)
{
    if (!QFileInfo::exists(oldConfigFile))
        return false;
    QSettings old(oldConfigFile, QSettings::IniFormat);
    if (old.value(QStringLiteral("moved_to_shared")).toBool())
        return false;
    bool moved = false;
    // The installer, or an earlier start, already said: that stands.
    if (!settings.autoWritten()) {
        if (old.contains(QStringLiteral("auto_check"))) {
            settings.setAutoUpdate(old.value(QStringLiteral("auto_check")).toBool());
            moved = true;
        }
        if (wasBeta && settings.channel() != QLatin1String("beta")) {
            settings.setChannel(QStringLiteral("beta"));
            moved = true;
        }
    }
    old.setValue(QStringLiteral("moved_to_shared"), true);
    old.sync();
    return moved;
}

}  // namespace SelfUpdate
