// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/Registry.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>
#endif

namespace Runtime {

QString MemoryRegistry::key(const QString& subKey, const QString& valueName)
{
    return (subKey + QLatin1Char('|') + valueName).toLower();
}

std::optional<QString> MemoryRegistry::readString(const QString& subKey, const QString& valueName)
{
    ++m_reads;
    const auto found = m_values.constFind(key(subKey, valueName));
    if (found == m_values.constEnd())
        return std::nullopt;
    return *found;
}

bool MemoryRegistry::writeString(const QString& subKey, const QString& valueName, const QString& data, QString* error)
{
    if (m_failNext) {
        m_failNext = false;
        if (error)
            *error = QStringLiteral("the registry refused the write");
        return false;
    }
    ++m_writes;
    m_values.insert(key(subKey, valueName), data);
    return true;
}

bool MemoryRegistry::removeValue(const QString& subKey, const QString& valueName, QString* error)
{
    if (m_failNext) {
        m_failNext = false;
        if (error)
            *error = QStringLiteral("the registry refused the removal");
        return false;
    }
    ++m_removes;
    m_values.remove(key(subKey, valueName));
    return true;
}

void MemoryRegistry::preset(const QString& subKey, const QString& valueName, const QString& data)
{
    m_values.insert(key(subKey, valueName), data);
}

int MemoryRegistry::valueCount() const
{
    return static_cast<int>(m_values.size());
}

#ifdef Q_OS_WIN

namespace {

QString windowsError(LONG code)
{
    return QStringLiteral("Windows error %1").arg(static_cast<qlonglong>(code));
}

}  // namespace

std::optional<QString> WindowsUserRegistry::readString(const QString& subKey, const QString& valueName)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(subKey.utf16()), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return std::nullopt;
    DWORD type = 0;
    DWORD size = 0;
    const LPCWSTR name = reinterpret_cast<LPCWSTR>(valueName.utf16());
    std::optional<QString> result;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) == ERROR_SUCCESS && type == REG_SZ) {
        std::wstring buffer(size / sizeof(wchar_t) + 1, L'\0');
        DWORD got = size;
        if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(buffer.data()), &got) == ERROR_SUCCESS) {
            buffer.resize(got / sizeof(wchar_t));
            while (!buffer.empty() && buffer.back() == L'\0')
                buffer.pop_back();
            result = QString::fromStdWString(buffer);
        }
    }
    RegCloseKey(key);
    return result;
}

bool WindowsUserRegistry::writeString(const QString& subKey, const QString& valueName, const QString& data, QString* error)
{
    HKEY key = nullptr;
    LONG code =
        RegCreateKeyExW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(subKey.utf16()), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (code != ERROR_SUCCESS) {
        if (error)
            *error = windowsError(code);
        return false;
    }
    const std::wstring wide = data.toStdWString();
    code = RegSetValueExW(key, reinterpret_cast<LPCWSTR>(valueName.utf16()), 0, REG_SZ, reinterpret_cast<const BYTE*>(wide.c_str()),
                          static_cast<DWORD>((wide.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    if (code != ERROR_SUCCESS && error)
        *error = windowsError(code);
    return code == ERROR_SUCCESS;
}

bool WindowsUserRegistry::removeValue(const QString& subKey, const QString& valueName, QString* error)
{
    HKEY key = nullptr;
    LONG code = RegOpenKeyExW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(subKey.utf16()), 0, KEY_SET_VALUE, &key);
    if (code == ERROR_FILE_NOT_FOUND)
        return true;  // no key, so no value
    if (code != ERROR_SUCCESS) {
        if (error)
            *error = windowsError(code);
        return false;
    }
    code = RegDeleteValueW(key, reinterpret_cast<LPCWSTR>(valueName.utf16()));
    RegCloseKey(key);
    if (code == ERROR_FILE_NOT_FOUND)
        return true;
    if (code != ERROR_SUCCESS && error)
        *error = windowsError(code);
    return code == ERROR_SUCCESS;
}

#else

std::optional<QString> WindowsUserRegistry::readString(const QString&, const QString&)
{
    return std::nullopt;
}

bool WindowsUserRegistry::writeString(const QString&, const QString&, const QString&, QString* error)
{
    if (error)
        *error = QStringLiteral("the registry only exists on Windows");
    return false;
}

bool WindowsUserRegistry::removeValue(const QString&, const QString&, QString* error)
{
    if (error)
        *error = QStringLiteral("the registry only exists on Windows");
    return false;
}

#endif

}  // namespace Runtime
