// SPDX-License-Identifier: GPL-3.0-only
#include "FolderTally.h"

#include <QDir>
#include <QHash>

namespace PortalPerf {

QString folderKey(const QString& path)
{
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    return clean.toLower();
#else
    return clean;
#endif
}

QList<int> countByFolder(const QStringList& folders, const QStringList& parents, const std::function<QString(const QString&)>& solid)
{
    // A thousand instances usually live in one or two folders, so the disk is asked
    // about those few folders and not about every instance.
    QHash<QString, int> perParent;
    QHash<QString, QString> spelled;
    for (const QString& parent : parents) {
        const QString key = folderKey(parent);
        perParent[key]++;
        if (!spelled.contains(key))
            spelled.insert(key, parent);
    }

    QHash<QString, QString> solidOf;
    auto solidKey = [&](const QString& key, const QString& path) {
        auto at = solidOf.constFind(key);
        if (at != solidOf.constEnd())
            return at.value();
        const QString value = folderKey(solid(path));
        solidOf.insert(key, value);
        return value;
    };

    QHash<QString, int> slotOf;
    QList<int> counts(folders.size(), 0);
    for (int i = 0; i < folders.size(); i++) {
        const QString key = solidKey(folderKey(folders.at(i)), folders.at(i));
        if (!slotOf.contains(key))
            slotOf.insert(key, i);
    }
    for (auto it = perParent.constBegin(); it != perParent.constEnd(); ++it) {
        const auto slot = slotOf.constFind(solidKey(it.key(), spelled.value(it.key())));
        if (slot != slotOf.constEnd())
            counts[slot.value()] += it.value();
    }
    return counts;
}

}  // namespace PortalPerf
