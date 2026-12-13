// SPDX-License-Identifier: GPL-3.0-only
#include "FavoritePlan.h"

#include <QCoreApplication>
#include <QSet>
#include <QVariantList>

namespace Favorites {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("Favorites", text);
}

QVariantList rows(const QList<Step>& steps)
{
    QVariantList out;
    for (const Step& s : steps)
        out.append(QVariantMap{ { "key", s.key }, { "title", s.title }, { "type", s.type }, { "note", s.note }, { "reason", s.reason }, { "detail", s.detail } });
    return out;
}

}  // namespace

Plan plan(const QList<Fact>& facts)
{
    Plan out;
    QSet<QString> seen;
    for (const Fact& f : facts) {
        if (f.key.isEmpty() || seen.contains(f.key))
            continue;
        seen.insert(f.key);
        Step step{ f.key, f.title, f.type, QString(), QString(), QString() };
        if (f.type == QLatin1String("modpack")) {
            step.reason = tr("Made as its own instance");
            out.packs.append(step);
        } else if (f.gone) {
            step.reason = f.goneFrom == QLatin1String("curseforge") ? tr("No longer on CurseForge")
                          : f.goneFrom == QLatin1String("modrinth") ? tr("No longer on Modrinth")
                                                                    : tr("No longer on Modrinth or CurseForge");
            out.gone.append(step);
        } else if (f.state == QLatin1String("installed") || f.state == QLatin1String("update")) {
            if (f.state == QLatin1String("update")) {
                step.note = tr("Has an update");
                out.updates++;
            }
            out.there.append(step);
        } else if (!f.known) {
            // Starred while the sites could not be reached: the install itself finds out, and says so if not.
            step.note = tr("Not checked yet");
            out.add.append(step);
        } else if (f.state == QLatin1String("incompatible")) {
            step.reason = f.reason;
            step.detail = f.detail;
            out.wontFit.append(step);
        } else {
            if (f.type == QLatin1String("shader") && !f.shaderLoader)
                step.note = tr("Needs Iris or Oculus to show");
            out.add.append(step);
        }
    }
    return out;
}

QVariantMap toVariant(const Plan& p)
{
    return {
        { "add", rows(p.add) },
        { "there", rows(p.there) },
        { "wontFit", rows(p.wontFit) },
        { "gone", rows(p.gone) },
        { "packs", rows(p.packs) },
        { "updates", p.updates },
        { "total", p.total() },
    };
}

bool loadsShaders(const QList<ModSeen>& mods)
{
    // Iris (Fabric, Quilt and NeoForge), its Forge port, OptiFine, and OptiFine run on Fabric.
    static const QSet<QString> loaders = { QStringLiteral("iris"), QStringLiteral("oculus"), QStringLiteral("optifine"), QStringLiteral("optifabric") };
    for (const ModSeen& mod : mods) {
        if (!mod.enabled)
            continue;
        if (!mod.modId.isEmpty()) {
            // Its own id says what it is; a library called "iris-compat" or a pack named for a flower is not Iris.
            if (loaders.contains(mod.modId.toLower()))
                return true;
            continue;
        }
        const QString name = mod.fileName.toLower();
        if (name.contains(QLatin1String("iris")) || name.contains(QLatin1String("oculus")) || name.contains(QLatin1String("optifine")))
            return true;
    }
    return false;
}

}  // namespace Favorites
