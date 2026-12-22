// SPDX-License-Identifier: GPL-3.0-only
#include "ExportSecrets.h"

#include <algorithm>

namespace Portal {

QVariant ExportSecrets::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_found.size())
        return {};
    const SecretScan::Found& found = m_found.at(index.row());
    switch (role) {
        case PathRole:
            return found.path;
        case WhyRole:
            return SecretScan::why(found);
        case NeededRole:
            return found.mayBeNeeded;
        case IncludedRole:
            return m_included.contains(found.path);
        default:
            return {};
    }
}

QHash<int, QByteArray> ExportSecrets::roleNames() const
{
    return { { PathRole, "path" }, { WhyRole, "why" }, { NeededRole, "needed" }, { IncludedRole, "included" } };
}

QSet<QString> ExportSecrets::included() const
{
    QSet<QString> out;
    for (const SecretScan::Found& found : m_found) {
        if (m_included.contains(found.path))
            out.insert(found.path);
    }
    return out;
}

int ExportSecrets::includedCount() const
{
    return static_cast<int>(included().size());
}

void ExportSecrets::setState(const QString& state)
{
    m_state = state;
    emit stateChanged();
}

void ExportSecrets::drop()
{
    if (!m_task)
        return;
    disconnect(m_task, nullptr, this, nullptr);
    m_task->abort();
    m_task->deleteLater();
    m_task.clear();
}

void ExportSecrets::look(const ExportSift::Ask& ask)
{
    drop();
    m_ask = ask;
    m_task = new ExportSift::SiftTask(ask, m_memory);
    m_task->setParent(this);
    connect(m_task, &Task::succeeded, this, [this, task = m_task.data()] {
        const ExportSift::Answer answer = task->takeAnswer();
        task->deleteLater();
        m_task.clear();
        show(answer);
    });
    // What was found before stays in sight until the new answer is here.
    setState(QStringLiteral("looking"));
    m_task->start();
}

void ExportSecrets::show(const ExportSift::Answer& answer)
{
    beginResetModel();
    m_found = answer.secrets.found;
    m_notLookedInto = answer.secrets.notLookedInto;
    m_servers = !answer.serverFiles.isEmpty() || !answer.instead.isEmpty();
    // Those the pack may need last: what is private for certain is read first.
    std::stable_sort(m_found.begin(), m_found.end(),
                     [](const SecretScan::Found& a, const SecretScan::Found& b) { return !a.mayBeNeeded && b.mayBeNeeded; });
    endResetModel();
    setState(!answer.listed ? QStringLiteral("failed") : m_found.isEmpty() ? QStringLiteral("clear") : QStringLiteral("found"));
    emit includedChanged();
}

void ExportSecrets::forget()
{
    drop();
    beginResetModel();
    m_found.clear();
    m_included.clear();
    m_notLookedInto.clear();
    m_servers = false;
    endResetModel();
    setState(QString());
    emit includedChanged();
}

bool ExportSecrets::agrees(const ExportSift::Answer& answer)
{
    QSet<QString> seen;
    for (const SecretScan::Found& found : std::as_const(m_found))
        seen.insert(found.path);
    const QList<SecretScan::Found>& now = answer.secrets.found;
    const bool known = std::all_of(now.cbegin(), now.cend(), [&seen](const SecretScan::Found& found) { return seen.contains(found.path); });
    if (known)
        return true;
    // This look is the newer one.
    drop();
    show(answer);
    return false;
}

QString ExportSecrets::stayed(const ExportSift::Answer& answer)
{
    QStringList parts;
    if (!answer.held.isEmpty())
        parts.append(tr("%n file(s) that may hold something private stayed on this PC.", nullptr, static_cast<int>(answer.held.size())));
    if (!answer.serverFiles.isEmpty() || !answer.instead.isEmpty())
        parts.append(tr("Servers you keep private were left out."));
    return parts.join(QLatin1Char(' '));
}

void ExportSecrets::setIncluded(int row, bool on)
{
    if (row < 0 || row >= m_found.size())
        return;
    const QString path = m_found.at(row).path;
    if (m_included.contains(path) == on)
        return;
    if (on)
        m_included.insert(path);
    else
        m_included.remove(path);
    emit dataChanged(index(row), index(row), { IncludedRole });
    emit includedChanged();
}

void ExportSecrets::stop()
{
    if (!m_task)
        return;
    drop();
    setState(QStringLiteral("cancelled"));
}

void ExportSecrets::again()
{
    if (m_ask.root.isEmpty())
        return;
    look(ExportSift::Ask(m_ask));
}

}  // namespace Portal
