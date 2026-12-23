// SPDX-License-Identifier: GPL-3.0-only
#include "SavedPacks.h"

#include <QCryptographicHash>

#include <algorithm>

namespace PortalAccount::SavedPacks {

QList<Instance> worthSaving(QList<Instance> all, qint64 now)
{
    all.removeIf([now](const Instance& one) { return one.seconds <= kPlayedAtLeast || one.lastPlayed <= 0 || now - one.lastPlayed > kPlayedWithin; });
    std::stable_sort(all.begin(), all.end(), [](const Instance& a, const Instance& b) { return a.seconds > b.seconds; });
    return all.mid(0, kMost);
}

qint64 firstRound(const QString& account, qint64 seen, int days)
{
    const QByteArray hash = QCryptographicHash::hash(account.toUtf8(), QCryptographicHash::Sha256);
    const int slot = (static_cast<uchar>(hash.at(0)) << 8 | static_cast<uchar>(hash.at(1))) % std::max(1, days * 24);
    return seen + slot * 60LL * 60 * 1000;
}

QString mark(QStringList files, const QString& minecraft, const QString& loader, const QString& loaderVersion)
{
    files.sort();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const QString& part : { minecraft, loader, loaderVersion })
        hash.addData(part.toUtf8() + '\n');
    for (const QString& file : std::as_const(files))
        hash.addData(file.toUtf8() + '\n');
    return QString::fromLatin1(hash.result().toHex().left(32));
}

bool isAuto(const QJsonObject& entry)
{
    return entry.value(QStringLiteral("auto")).toBool();
}

bool isThere(const QJsonObject& entry)
{
    return !entry.value(QStringLiteral("blob")).toString().isEmpty();
}

qint64 roomTaken(const QJsonObject& all)
{
    qint64 taken = 0;
    for (auto it = all.begin(); it != all.end(); ++it) {
        if (isAuto(it.value().toObject()) && isThere(it.value().toObject()))
            taken += static_cast<qint64>(it.value().toObject().value(QStringLiteral("size")).toDouble());
    }
    return taken;
}

QStringList toDrop(const QJsonObject& all, const QJsonObject& mine, const QJsonObject& goneSince, qint64 now)
{
    struct Kept {
        QString key;
        double played;
    };
    QStringList out;
    QList<Kept> kept;
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        const QJsonObject entry = all.value(it.key()).toObject();
        if (!isAuto(entry) || !isThere(entry))
            continue;
        const double since = goneSince.value(it.key()).toDouble();
        if (since > 0 && static_cast<double>(now) - since > static_cast<double>(kStaysFor))
            out.append(it.key());
        else
            kept.append({ it.key(), entry.value(QStringLiteral("played")).toDouble() });
    }
    std::stable_sort(kept.begin(), kept.end(), [](const Kept& a, const Kept& b) { return a.played > b.played; });
    for (qsizetype i = kMost; i < kept.size(); ++i)
        out.append(kept.at(i).key);
    return out;
}

}  // namespace PortalAccount::SavedPacks
