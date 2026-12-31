// SPDX-License-Identifier: GPL-3.0-only
#include "ProtocolKey.h"

#include <QDir>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace PlayFlow::ProtocolKey {

QString commandFor(const QString& program)
{
    return QStringLiteral("\"%1\" \"%2\"").arg(QDir::toNativeSeparators(program), QStringLiteral("%1"));
}

#ifdef Q_OS_WIN

namespace {

std::wstring wide(const QString& text)
{
    return text.toStdWString();
}

// The default value of <root>\<path>, or nothing when the key or the value is not there.
bool readDefault(const QString& path, QString& out, HKEY root = HKEY_CURRENT_USER)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, wide(path).c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    DWORD type = 0;
    DWORD bytes = 0;
    bool ok = RegQueryValueExW(key, nullptr, nullptr, &type, nullptr, &bytes) == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ);
    if (ok) {
        std::wstring buffer(bytes / sizeof(wchar_t) + 1, L'\0');
        ok = RegQueryValueExW(key, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(buffer.data()), &bytes) == ERROR_SUCCESS;
        if (ok)
            out = QString::fromWCharArray(buffer.c_str());
    }
    RegCloseKey(key);
    return ok;
}

bool writeValue(const QString& path, const QString& name, const QString& value, QString* error)
{
    HKEY key = nullptr;
    const LSTATUS made = RegCreateKeyExW(HKEY_CURRENT_USER, wide(path).c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (made != ERROR_SUCCESS) {
        if (error)
            *error = QStringLiteral("could not make HKCU\\%1 (%2)").arg(path).arg(made);
        return false;
    }
    const std::wstring data = wide(value);
    const LSTATUS set = RegSetValueExW(key, name.isEmpty() ? nullptr : wide(name).c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(data.c_str()),
                                       static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    if (set != ERROR_SUCCESS) {
        if (error)
            *error = QStringLiteral("could not write HKCU\\%1 (%2)").arg(path).arg(set);
        return false;
    }
    return true;
}

// The program in an open command: the first quoted part, or the first word.
QString programIn(const QString& command)
{
    const QString text = command.trimmed();
    if (text.startsWith(QLatin1Char('"'))) {
        const qsizetype end = text.indexOf(QLatin1Char('"'), 1);
        return end > 0 ? text.mid(1, end - 1) : QString();
    }
    return text.section(QLatin1Char(' '), 0, 0);
}

bool samePath(const QString& a, const QString& b)
{
    const QString left = QDir::cleanPath(QFileInfo(a).absoluteFilePath());
    const QString right = QDir::cleanPath(QFileInfo(b).absoluteFilePath());
    return left.compare(right, Qt::CaseInsensitive) == 0;
}

}  // namespace

State state(const QString& classes, const QString& scheme, const QString& program)
{
    const QString root = classes + QLatin1Char('\\') + scheme;
    QString command;
    if (!readDefault(root + QStringLiteral("\\shell\\open\\command"), command) || command.trimmed().isEmpty())
        return State::Missing;
    return samePath(programIn(command), program) ? State::Ours : State::Elsewhere;
}

bool write(const QString& classes, const QString& scheme, const QString& label, const QString& program, QString* error)
{
    const QString root = classes + QLatin1Char('\\') + scheme;
    const QString exe = QDir::toNativeSeparators(program);
    return writeValue(root, QString(), label, error) && writeValue(root, QStringLiteral("URL Protocol"), QString(), error) &&
           writeValue(root + QStringLiteral("\\DefaultIcon"), QString(), QStringLiteral("\"%1\",0").arg(exe), error) &&
           writeValue(root + QStringLiteral("\\shell\\open\\command"), QString(), commandFor(exe), error);
}

Loan::Loan(const QString& classes, const QString& scheme, const QString& label, const QString& program)
    : m_root(classes + QLatin1Char('\\') + scheme), m_program(program)
{
    const QString open = m_root + QStringLiteral("\\shell\\open\\command");
    const State now = state(classes, scheme, program);
    if (now == State::Ours)
        return;
    if (now == State::Elsewhere) {
        QString before;
        if (readDefault(open, before) && writeValue(open, QString(), commandFor(program), nullptr))
            m_before = before;
        return;
    }
    QString everybodys;
    const bool hides = readDefault(open, everybodys, HKEY_LOCAL_MACHINE) && !everybodys.trimmed().isEmpty();
    m_hides = write(classes, scheme, label, program) && hides;
}

Loan::~Loan()
{
    if (m_before.isNull() && !m_hides)
        return;
    // Unless it was given to somebody else in the meantime
    const QString open = m_root + QStringLiteral("\\shell\\open\\command");
    QString now;
    if (!readDefault(open, now) || !samePath(programIn(now), m_program))
        return;
    if (m_hides)
        RegDeleteTreeW(HKEY_CURRENT_USER, wide(m_root).c_str());
    else
        writeValue(open, QString(), m_before, nullptr);
}

bool removeScratch(const QString& key)
{
    if (key.isEmpty() || key.startsWith(QLatin1String("Software\\Classes"), Qt::CaseInsensitive) ||
        !key.startsWith(QLatin1String("Software\\"), Qt::CaseInsensitive))
        return false;
    return RegDeleteTreeW(HKEY_CURRENT_USER, wide(key).c_str()) == ERROR_SUCCESS;
}

#else

State state(const QString&, const QString&, const QString&)
{
    return State::Ours;
}

bool write(const QString&, const QString&, const QString&, const QString&, QString* error)
{
    if (error)
        *error = QStringLiteral("only Windows keeps link handlers in the registry");
    return false;
}

Loan::Loan(const QString&, const QString&, const QString&, const QString&) {}
Loan::~Loan() = default;

bool removeScratch(const QString&)
{
    return false;
}

#endif

bool ensure(const QString& classes, const QString& scheme, const QString& label, const QString& program, QString* error)
{
    if (state(classes, scheme, program) == State::Ours)
        return false;
    return write(classes, scheme, label, program, error);
}

}  // namespace PlayFlow::ProtocolKey
