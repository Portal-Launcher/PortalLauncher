// SPDX-License-Identifier: GPL-3.0-only
#include "ShellCovers.h"

#include <QCryptographicHash>
#include <QSet>
#include <QtGlobal>

#include <algorithm>

namespace Portal {

namespace {

// FNV-1a with a final mix, so near-identical names still land on different covers.
quint32 spread(const QString& text)
{
    quint32 h = 2166136261u;
    for (const QChar c : text) {
        h ^= c.unicode();
        h *= 16777619u;
    }
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h;
}

// Twelve hex digits: two different pictures for one instance will not share a name.
constexpr qsizetype StampLength = 12;

}  // namespace

QString coverCopyName(const QString& instanceId, const QString& suffix, const QByteArray& bytes)
{
    const QByteArray stamp = QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex().left(StampLength);
    return instanceId + QLatin1Char('-') + QString::fromLatin1(stamp) + QLatin1Char('.') + suffix.toLower();
}

QString coverCopyOwner(const QString& fileName)
{
    const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
    const QString base = dot < 0 ? fileName : fileName.left(dot);
    const qsizetype dash = base.lastIndexOf(QLatin1Char('-'));
    if (dash <= 0 || base.size() - dash - 1 != StampLength)
        return {};
    for (qsizetype i = dash + 1; i < base.size(); i++) {
        const QChar c = base.at(i);
        if (!((c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))))
            return {};
    }
    return base.left(dash);
}

QString iconCopyKey(const QString& baseName, const QByteArray& bytes)
{
    const QByteArray stamp = QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex().left(8);
    return baseName + QLatin1Char('-') + QString::fromLatin1(stamp);
}

int CoverPicker::base(const QString& name) const
{
    if (m_names.isEmpty())
        return -1;
    return static_cast<int>(spread(name) % static_cast<quint32>(m_names.size()));
}

QString CoverPicker::baseName(const QString& name) const
{
    const int at = base(name);
    return at < 0 ? QString() : m_names.at(at);
}

QList<int> CoverPicker::assign(const QList<Card>& cards, int columns) const
{
    QList<int> out;
    out.reserve(cards.size());
    const int total = count();
    columns = std::max(1, columns);

    int groupStart = 0;
    QSet<int> used;
    for (int i = 0; i < cards.size(); i++) {
        const Card& card = cards.at(i);
        if (i > 0 && card.group != cards.at(i - 1).group) {
            groupStart = i;
            used.clear();
        }
        if (!card.usesDefault || total == 0) {
            out.append(-1);
            continue;
        }

        // Where this card sits in its own group's grid decides who its neighbours are.
        const int at = i - groupStart;
        int left = -1;
        int above = -1;
        if (at % columns != 0)
            left = out.at(i - 1);
        if (at >= columns)
            above = out.at(i - columns);
        // Every picture has been used once in this group: start a second round.
        if (used.size() >= total)
            used.clear();

        const int first = base(card.name);
        int pick = first;
        // Pictures nobody has used in this group and no neighbour shows; failing
        // that, one no neighbour shows; failing that, its own pick.
        for (int pass = 0; pass < 2; pass++) {
            bool found = false;
            for (int step = 0; step < total; step++) {
                const int candidate = (first + step) % total;
                if (candidate == left || candidate == above)
                    continue;
                if (pass == 0 && used.contains(candidate))
                    continue;
                pick = candidate;
                found = true;
                break;
            }
            if (found)
                break;
        }
        used.insert(pick);
        out.append(pick);
    }
    return out;
}

}  // namespace Portal
