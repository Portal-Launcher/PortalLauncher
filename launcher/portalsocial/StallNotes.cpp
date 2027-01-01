// SPDX-License-Identifier: GPL-3.0-only
#include "StallNotes.h"

#include <algorithm>

namespace PortalSocial {

namespace {

// The same as for the sums in RunNotes: loading is over by then.
constexpr qint64 SettleMs = 60000;
constexpr qint64 WorldMs = 30000;
// The helper looks for a new world, and at Java's memory, once a second.
constexpr qint64 SecondMs = 1100;
constexpr int AsleepMs = 30000;
// A mod that only stands around a call of the game is in the list for as long as the game's own work takes. This close to
// the inside it does something itself.
constexpr qsizetype Inside = 6;

bool standsAround(const QString& call)
{
    return call.contains(QLatin1String(".wrapOperation$")) || call.contains(QLatin1String(".wrapMethod$")) || call.contains(QLatin1String(".redirect$"));
}

}  // namespace

QList<Stall> stallsOf(const QByteArray& frames)
{
    QList<Stall> all;
    QList<qint64> worlds;
    QList<std::pair<qint64, double>> tidied;
    qint64 title = -1;
    qint64 first = -1;
    for (const QByteArray& raw : frames.split('\n')) {
        if (raw.startsWith("# stall ")) {
            const QList<QByteArray> words = raw.simplified().split(' ');
            if (words.size() < 5)
                continue;
            Stall stall{ words[2].toLongLong(), words[3].toInt(), {} };
            for (const QByteArray& sample : words.mid(4, 16))
                stall.samples.append(QString::fromLatin1(sample.left(16 * 1024)).split(QLatin1Char(','), Qt::SkipEmptyParts));
            if (stall.at > 0 && stall.ms > 0 && stall.ms < AsleepMs)
                all.append(stall);
            continue;
        }
        if (!raw.startsWith('#')) {
            if (first < 0 && !raw.isEmpty())
                first = raw.left(raw.indexOf(' ')).toLongLong();
            continue;
        }
        const QList<QByteArray> words = raw.simplified().split(' ');
        if (words.size() == 4 && words[1] == "marker" && words[2] == "title-screen")
            title = words[3].toLongLong();
        else if (words.size() == 3 && words[1] == "world")
            worlds.append(words[2].toLongLong());
        else if (words.size() == 6 && words[1] == "gc")
            tidied.append({ words[2].toLongLong(), words[3].toDouble() });
    }
    const qint64 from = std::max<qint64>(0, title >= 0 ? title : first) + SettleMs;
    all.removeIf([&](const Stall& stall) {
        const qint64 began = stall.at - stall.ms;
        if (began < from)
            return true;
        if (std::any_of(worlds.cbegin(), worlds.cend(), [&](qint64 world) { return began < world + WorldMs && stall.at > world - SecondMs; }))
            return true;
        double memory = 0;
        for (const auto& [at, ms] : std::as_const(tidied)) {
            if (at >= began && at <= stall.at + SecondMs)
                memory += ms;
        }
        return memory >= stall.ms / 2.0;
    });
    return all;
}

QString modIn(const Stall& stall, const CrashTrace::Owners& owners)
{
    QMap<QString, int> votes;
    for (const QStringList& sample : stall.samples) {
        // As an error has its lines, so what reads a crash reads this.
        QString text = QStringLiteral("Description: The picture stood still\n\njava.lang.Error: Not answering\n");
        for (qsizetype i = 0; i < sample.size(); i++) {
            if (i < Inside || !standsAround(sample.at(i)))
                text += QStringLiteral("\tat ") + sample.at(i) + QStringLiteral("()\n");
        }
        const CrashTrace::Place place = CrashTrace::placeOf(CrashTrace::crashIn(text), owners);
        // Only a mod that is here, and none that merely hands the call on.
        if (!place.file.isEmpty() && !place.mod.isEmpty() && !owners.passesOn(place.file))
            votes[place.mod]++;
    }
    for (auto it = votes.cbegin(); it != votes.cend(); ++it) {
        if (it.value() * 2 > stall.samples.size())
            return it.key();
    }
    return {};
}

QMap<QString, int> blame(const QList<Stall>& stalls, const CrashTrace::Owners& owners)
{
    QMap<QString, int> out;
    if (owners.isEmpty())
        return out;
    for (const Stall& stall : stalls) {
        if (const QString mod = modIn(stall, owners); !mod.isEmpty())
            out[mod]++;
    }
    return out;
}

}  // namespace PortalSocial
