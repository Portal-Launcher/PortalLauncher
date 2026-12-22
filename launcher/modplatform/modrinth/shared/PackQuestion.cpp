// SPDX-License-Identifier: GPL-3.0-only
#include "PackQuestion.h"

namespace ModrinthShared {

QString PackQuestion::title() const
{
    if (!files.isEmpty())
        return files.size() == 1 ? tr("Add 1 file that is not from Modrinth?") : tr("Add %1 files that are not from Modrinth?").arg(files.size());
    if (settings > 0)
        return tr("Take the owner's settings?");
    return tr("Make room for the pack's version?");
}

QString PackQuestion::detail() const
{
    QStringList out;
    if (!files.isEmpty())
        out.append(files.size() == 1 ? tr("The owner uploaded it, and nobody else has checked it.") : tr("The owner uploaded them, and nobody else has checked them."));
    if (settings > 0) {
        if (files.isEmpty())
            out.append(settings == 1 ? tr("This version changes 1 settings file, and nobody else has checked it.") : tr("This version changes %1 settings files, and nobody else has checked them.").arg(settings));
        else
            out.append(settings == 1 ? tr("1 settings file comes along, which nobody has checked either.") : tr("%1 settings files come along, which nobody has checked either.").arg(settings));
    }
    if (!files.isEmpty() || settings > 0)
        out.append(tr("Only say yes if you trust whoever shares this pack."));
    if (ownSettings > 0)
        out.append(ownSettings == 1 ? tr("You changed 1 of the settings files yourself; your version is kept in this instance's backups folder.")
                                    : tr("You changed %1 of the settings files yourself; your versions are kept in this instance's backups folder.").arg(ownSettings));
    if (!own.isEmpty())
        out.append(own.size() == 1 ? tr("1 file of your own is replaced; yours is kept in this instance's backups folder.")
                                   : tr("%1 files of your own are replaced; yours are kept in this instance's backups folder.").arg(own.size()));
    if (!doubles.isEmpty())
        out.append(doubles.size() == 1 ? tr("1 mod you added yourself is switched off, because the pack has it too.")
                                       : tr("%1 mods you added yourself are switched off, because the pack has them too.").arg(doubles.size()));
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
