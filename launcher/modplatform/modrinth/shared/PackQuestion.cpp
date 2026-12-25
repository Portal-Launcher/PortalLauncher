// SPDX-License-Identifier: GPL-3.0-only
#include "PackQuestion.h"

namespace ModrinthShared {

QString PackQuestion::title() const
{
    if (!files.isEmpty())
        return tr("Add %Ln files that are not from Modrinth?", "", files.size());
    if (settings > 0)
        return tr("Take the owner's config files?");
    return tr("Make room for the pack's version?");
}

QString PackQuestion::detail() const
{
    QStringList out;
    if (!files.isEmpty())
        out.append(files.size() == 1 ? tr("The owner uploaded it, and nobody else has checked it.") : tr("The owner uploaded them, and nobody else has checked them."));
    if (settings > 0) {
        if (files.isEmpty())
            out.append(tr("This version changes %Ln config files, and nobody else has checked them.", "", settings));
        else
            out.append(tr("%Ln config files are included. Nobody has checked those either.", "", settings));
    }
    if (!files.isEmpty() || settings > 0)
        out.append(tr("Only say yes if you trust whoever shares this pack."));
    if (ownSettings > 0)
        out.append(tr("You changed %Ln of the config files yourself; your versions are kept in this instance's backups folder.", "", ownSettings));
    if (!own.isEmpty())
        out.append(tr("%Ln files of your own are replaced; yours are kept in this instance's backups folder.", "", own.size()));
    if (!doubles.isEmpty())
        out.append(tr("%Ln mods you added yourself are switched off, because the pack has them too.", "", doubles.size()));
    return out.join(QLatin1Char(' '));
}

QString PackQuestion::yes() const
{
    if (!files.isEmpty())
        return files.size() == 1 ? tr("Add the file and update") : tr("Add the files and update");
    return settings > 0 ? tr("Take them and update") : tr("Update");
}

QList<PackQuestion::Row> PackQuestion::rows() const
{
    QList<Row> out;
    for (const QString& name : files)
        out.append({ name, tr("Not from Modrinth") });
    for (const QString& name : own)
        out.append({ name, tr("Yours, replaced") });
    for (const QString& name : doubles)
        out.append({ name, tr("Yours, switched off") });
    return out;
}

QStringList PackQuestion::lines() const
{
    QStringList out = files;
    for (const QString& name : own)
        out.append(tr("%1 (yours, replaced)").arg(name));
    for (const QString& name : doubles)
        out.append(tr("%1 (yours, switched off)").arg(name));
    return out;
}

}  // namespace ModrinthShared
