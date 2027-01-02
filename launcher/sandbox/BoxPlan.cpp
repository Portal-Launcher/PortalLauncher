// SPDX-License-Identifier: GPL-3.0-only
#include "BoxPlan.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>

#include <algorithm>

namespace Sandbox {

namespace {

QString clean(const QString& path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

bool same(const QString& a, const QString& b)
{
    return !a.isEmpty() && clean(a).compare(clean(b), Qt::CaseInsensitive) == 0;
}

// As it is called below the profile, so a name somewhere else on the PC means nothing.
bool below(const QString& path, const QString& root, std::initializer_list<const char*> names)
{
    if (root.isEmpty())
        return false;
    return std::any_of(names.begin(), names.end(), [&](const char* name) { return isInside(path, clean(root) + QLatin1Char('/') + QLatin1String(name)); });
}

QJsonObject toJson(const QMap<QString, qint64>& given)
{
    QJsonObject out;
    for (auto it = given.cbegin(); it != given.cend(); ++it)
        out.insert(it.key(), QString::number(it.value()));
    return out;
}

QMap<QString, qint64> fromJson(const QJsonObject& object)
{
    QMap<QString, qint64> out;
    for (auto it = object.begin(); it != object.end(); ++it)
        out.insert(it.key(), it.value().toString().toLongLong());
    return out;
}

}  // namespace

bool isInside(const QString& path, const QString& folder)
{
    if (path.isEmpty() || folder.isEmpty())
        return false;
    const QString one = clean(path);
    const QString of = clean(folder);
    return one.startsWith(of, Qt::CaseInsensitive) && (one.size() == of.size() || of.endsWith(QLatin1Char('/')) || one.at(of.size()) == QLatin1Char('/'));
}

QStringList filesIn(const QStringList& arguments)
{
    QStringList out;
    QSet<QString> seen;
    const auto take = [&](QString text) {
        text = text.trimmed();
        if (text.startsWith(QLatin1String("file:///")))
            text = text.mid(8);
        const QFileInfo info(text);
        if (text.isEmpty() || !info.isAbsolute() || !info.isFile())
            return;
        const QString path = clean(info.absoluteFilePath());
        if (!seen.contains(path.toLower())) {
            seen.insert(path.toLower());
            out.append(path);
        }
    };
    for (const QString& argument : arguments) {
        QString rest = argument;
        if (rest.startsWith(QLatin1String("-javaagent:")) || rest.startsWith(QLatin1String("-agentpath:")))
            rest = rest.section(QLatin1Char(':'), 1);
        else if (rest.startsWith(QLatin1Char('-')) && rest.contains(QLatin1Char('=')))
            rest = rest.section(QLatin1Char('='), 1);
        else if (rest.startsWith(QLatin1Char('@')))
            rest = rest.mid(1);
        for (const QString& part : rest.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
            take(part);
            // An agent's options come behind the jar.
            if (const qsizetype at = part.indexOf(QLatin1Char('=')); at > 0)
                take(part.left(at));
        }
    }
    return out;
}

QProcessEnvironment environmentFor(const QProcessEnvironment& whole, const QStringList& own, const QString& home, const QString& temp)
{
    static const QSet<QString> needed{
        QStringLiteral("ALLUSERSPROFILE"), QStringLiteral("COMPUTERNAME"), QStringLiteral("COMSPEC"), QStringLiteral("DRIVERDATA"),
        QStringLiteral("LANG"), QStringLiteral("LC_ALL"), QStringLiteral("NUMBER_OF_PROCESSORS"), QStringLiteral("OS"), QStringLiteral("PATH"),
        QStringLiteral("PATHEXT"), QStringLiteral("PROCESSOR_ARCHITECTURE"), QStringLiteral("PROCESSOR_IDENTIFIER"),
        QStringLiteral("PROCESSOR_LEVEL"), QStringLiteral("PROCESSOR_REVISION"), QStringLiteral("PROGRAMDATA"), QStringLiteral("PROGRAMFILES"),
        QStringLiteral("PROGRAMFILES(X86)"), QStringLiteral("PROGRAMW6432"), QStringLiteral("COMMONPROGRAMFILES"),
        QStringLiteral("COMMONPROGRAMFILES(X86)"), QStringLiteral("COMMONPROGRAMW6432"), QStringLiteral("PUBLIC"), QStringLiteral("SESSIONNAME"),
        QStringLiteral("SYSTEMDRIVE"), QStringLiteral("SYSTEMROOT"), QStringLiteral("TZ"), QStringLiteral("USERNAME"), QStringLiteral("WINDIR")
    };
    static const QStringList families{ QStringLiteral("INST_"), QStringLiteral("__GL"), QStringLiteral("__NV"), QStringLiteral("VK_"), QStringLiteral("MESA_"),
                                       QStringLiteral("GALLIUM_"), QStringLiteral("ALSOFT_"), QStringLiteral("SDL_"), QStringLiteral("LWJGL_"),
                                       QStringLiteral("JAVA_"), QStringLiteral("_JAVA_"), QStringLiteral("JDK_JAVA_"), QStringLiteral("AMD_"),
                                       QStringLiteral("DXVK_") };
    QProcessEnvironment out;
    for (const QString& key : whole.keys()) {
        const QString upper = key.toUpper();
        const bool family = std::any_of(families.begin(), families.end(), [&upper](const QString& start) { return upper.startsWith(start); });
        if (needed.contains(upper) || family || own.contains(key, Qt::CaseInsensitive))
            out.insert(key, whole.value(key));
    }
    // Mods keep things beside the game here. In the sandbox it is a folder that is theirs.
    const QString homeHere = QDir::toNativeSeparators(home);
    const QString tempHere = QDir::toNativeSeparators(temp);
    out.insert(QStringLiteral("USERPROFILE"), homeHere);
    out.insert(QStringLiteral("HOME"), homeHere);
    out.insert(QStringLiteral("APPDATA"), homeHere + QDir::separator() + QStringLiteral("AppData") + QDir::separator() + QStringLiteral("Roaming"));
    // Windows puts the box's own folder behind this one, and behind the two below as well, whatever they say.
    out.insert(QStringLiteral("LOCALAPPDATA"), QDir::toNativeSeparators(QDir::cleanPath(home + QStringLiteral("/../../../.."))));
    out.insert(QStringLiteral("TEMP"), tempHere);
    out.insert(QStringLiteral("TMP"), tempHere);
    return out;
}

Places Places::here()
{
    Places out;
    out.profile = clean(QDir::homePath());
    out.roaming = clean(qEnvironmentVariable("APPDATA", out.profile + QStringLiteral("/AppData/Roaming")));
    out.local = clean(qEnvironmentVariable("LOCALAPPDATA", out.profile + QStringLiteral("/AppData/Local")));
    out.startup = out.roaming + QStringLiteral("/Microsoft/Windows/Start Menu/Programs/Startup");
    for (const char* name : { "SystemRoot", "ProgramFiles", "ProgramFiles(x86)", "ProgramData" }) {
        if (const QString path = qEnvironmentVariable(name); !path.isEmpty())
            out.system.append(clean(path));
    }
    return out;
}

Place placeOf(const QString& path, const Places& places)
{
    if (isInside(path, places.game) || isInside(path, places.home))
        return Place::Own;
    const QString name = clean(path).section(QLatin1Char('/'), -1).toLower();
    if (isInside(path, places.data) && name.startsWith(QLatin1String("accounts")))
        return Place::SignIn;
    for (const QString& folder : places.instances) {
        if (isInside(path, folder))
            return isInside(path, places.instance) ? Place::Own : Place::OtherInstance;
    }
    if (isInside(path, places.instance))
        return Place::Own;
    if (isInside(path, places.data))
        return Place::Launcher;
    if (isInside(path, places.startup))
        return Place::Startup;
    if (below(path, places.local, { "Google/Chrome", "Chromium", "Microsoft/Edge", "BraveSoftware", "Vivaldi", "Mozilla", "Yandex", "Arc", "Packages/TheBrowserCompany.Arc_ttt1ap7aakyb4" }) ||
        below(path, places.roaming, { "Mozilla", "Opera Software", "zen", "librewolf", "Waterfox" }))
        return Place::Browser;
    if (below(path, places.roaming, { "discord", "discordptb", "discordcanary", "Vesktop", "vesktop" }) || below(path, places.local, { "Discord", "DiscordPTB", "DiscordCanary" }))
        return Place::Discord;
    if (path.contains(QLatin1String("/Steam/"), Qt::CaseInsensitive) || path.endsWith(QLatin1String("/Steam"), Qt::CaseInsensitive) ||
        below(path, places.local, { "Steam" }))
        return Place::Steam;
    // Another launcher's sign-in, which is as good as Portal's.
    if (below(path, places.roaming, { ".minecraft/launcher_accounts.json", ".minecraft/launcher_accounts_microsoft_store.json", "PrismLauncher/accounts.json", "ModrinthApp/app.db" }) ||
        below(path, places.profile, { ".ssh", ".aws", ".gnupg" }) || below(path, places.roaming, { "Microsoft/Credentials", "Microsoft/Protect" }) ||
        below(path, places.local, { "Microsoft/Credentials" }))
        return Place::SignIn;
    for (const QString& folder : places.system) {
        if (isInside(path, folder))
            return Place::System;
    }
    return Place::Elsewhere;
}

bool mayAllow(const QString& folder, const Places& places, QString* why)
{
    const auto no = [why](const QString& text) {
        if (why)
            *why = text;
        return false;
    };
    const QString path = clean(folder);
    if (path.isEmpty() || !QDir::isAbsolutePath(path) || path.startsWith(QLatin1String("//")))
        return no(QCoreApplication::translate("Sandbox", "Only a folder on this PC can be allowed."));
    if (placeOf(path, places) != Place::Elsewhere)
        return no(QCoreApplication::translate("Sandbox", "This folder stays closed to games."));
    // What contains one of those is as good as it.
    QStringList closed{ places.data, places.profile, places.roaming, places.local, places.startup, places.instance };
    closed += places.instances;
    closed += places.system;
    for (const QString& one : closed) {
        if (isInside(one, path))
            return no(QCoreApplication::translate("Sandbox", "That is too much. Pick a folder further in."));
    }
    // What a program keeps is a folder or two further in, and the browsers are among them.
    for (const QString& all : { places.roaming, places.local }) {
        if (same(path.section(QLatin1Char('/'), 0, -2), all))
            return no(QCoreApplication::translate("Sandbox", "That is too much. Pick a folder further in."));
    }
    // The drive itself, and the big folders of the profile.
    if (QDir(path).isRoot())
        return no(QCoreApplication::translate("Sandbox", "That is too much. Pick a folder further in."));
    for (const char* name : { "Desktop", "Documents", "Downloads", "Pictures", "Videos", "Music", "OneDrive", "OneDrive/Desktop", "OneDrive/Documents", "OneDrive/Pictures" }) {
        if (same(path, places.profile + QLatin1Char('/') + QLatin1String(name)))
            return no(QCoreApplication::translate("Sandbox", "That is too much. Pick a folder further in."));
    }
    return true;
}

QString folderToAllow(const QString& path, bool isFolder, const Places& places)
{
    const QString folder = isFolder ? clean(path) : clean(path).section(QLatin1Char('/'), 0, -2);
    return mayAllow(folder, places) ? folder : QString();
}

QStringList readFolders(const QString& kept)
{
    QStringList out;
    const QJsonArray array = QJsonDocument::fromJson(kept.toUtf8()).array();
    for (const QJsonValue& one : array) {
        if (const QString path = clean(one.toString()); !path.isEmpty() && path != QLatin1String(".") && !out.contains(path, Qt::CaseInsensitive))
            out.append(path);
    }
    return out;
}

QString keepFolders(const QStringList& folders)
{
    return folders.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(folders)).toJson(QJsonDocument::Compact));
}

BoxBook BoxBook::read(const QJsonObject& json)
{
    BoxBook out;
    out.shared = fromJson(json.value(QStringLiteral("shared")).toObject());
    const QJsonArray array = json.value(QStringLiteral("boxes")).toArray();
    for (const QJsonValue& value : array) {
        const QJsonObject o = value.toObject();
        Box box;
        box.name = o.value(QStringLiteral("name")).toString();
        box.instance = o.value(QStringLiteral("instance")).toString();
        box.given = fromJson(o.value(QStringLiteral("given")).toObject());
        box.known = o.value(QStringLiteral("known")).toBool();
        for (const QJsonValue& link : o.value(QStringLiteral("links")).toArray())
            box.links.append(link.toString());
        // The name goes to Windows, which makes and removes a folder by it.
        if (box.name.startsWith(QLatin1String("PortalBox.")) && box.name.size() <= 64)
            out.boxes.append(box);
    }
    return out;
}

QJsonObject BoxBook::write() const
{
    QJsonArray array;
    for (const Box& box : boxes) {
        array.append(QJsonObject{ { "name", box.name },
                                  { "instance", box.instance },
                                  { "given", toJson(box.given) },
                                  { "links", QJsonArray::fromStringList(box.links) },
                                  { "known", box.known } });
    }
    return { { "version", 1 }, { "shared", toJson(shared) }, { "boxes", array } };
}

BoxBook::Box* BoxBook::find(const QString& instance)
{
    for (Box& box : boxes) {
        if (same(box.instance, instance))
            return &box;
    }
    return nullptr;
}

BoxBook::Box& BoxBook::boxFor(const QString& instance)
{
    if (Box* box = find(instance))
        return *box;
    Box box;
    // By chance, not from the path: a copy that is moved here later must not find the door open.
    box.name = QStringLiteral("PortalBox.") + QUuid::createUuid().toString(QUuid::Id128).left(20);
    box.instance = clean(instance);
    boxes.append(box);
    return boxes.last();
}

void BoxBook::drop(const QString& name)
{
    boxes.removeIf([&name](const Box& box) { return box.name == name; });
}

}  // namespace Sandbox
