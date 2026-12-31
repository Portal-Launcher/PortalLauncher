// SPDX-License-Identifier: GPL-3.0-only
#include "CrashTrace.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>

#include "portalsocial/HelpReport.h"

namespace CrashTrace {

namespace {

// An error is a few dozen lines, and a few hundred with every cause. More than this is something else.
constexpr int kMostLines = 1200;

struct Line {
    QStringView text;
    qsizetype at = 0;
    qsizetype next = 0;
};

Line lineFrom(QStringView all, qsizetype at)
{
    qsizetype end = all.indexOf(QLatin1Char('\n'), at);
    if (end < 0)
        end = all.size();
    qsizetype stop = end;
    if (stop > at && all.at(stop - 1) == QLatin1Char('\r'))
        --stop;
    return { all.mid(at, stop - at), at, end + 1 };
}

// "[12:00:09] [Render thread/ERROR] [minecraft/Main]: " in front of what a log says.
QStringView withoutStamp(QStringView line)
{
    if (!line.startsWith(QLatin1Char('[')))
        return line;
    static const QRegularExpression stamp(QStringLiteral(R"(^(?:\[[^\]]*\]\s?)+(?:\([^)]*\)\s?)?:?\s?)"));
    const auto match = stamp.match(line.toString());
    return match.hasMatch() ? line.mid(match.capturedLength()) : line;
}

// "java.lang.IllegalStateException: Rendering overlay" as { error, message }. class_148 is what Fabric calls Minecraft's
// own "this crashed" error.
bool readHead(QStringView line, Trace* into)
{
    static const QRegularExpression head(
        QStringLiteral(R"(^(?:Exception in thread \x22[^\x22]*\x22 |Caused by: )?((?:[a-zA-Z_$][\w$]*\.)+[\w$]*(?:Exception|Error|Throwable|Failure|class_148)[\w$]*)(?::\s*(.*))?$)"));
    const auto match = head.match(line.trimmed().toString());
    if (!match.hasMatch())
        return false;
    into->error = match.captured(1);
    into->message = match.captured(2).trimmed();
    return true;
}

// Mixin puts a mod's code into Minecraft's own classes and writes whose it is in the name: "handler$zza000$sodium$tick".
QString modInMethod(const QString& method)
{
    static const QRegularExpression handler(QStringLiteral(R"(^[a-zA-Z]+\$[a-z]{3}[0-9a-z]{3}\$([a-z0-9_-]+)\$)"));
    static const QRegularExpression merged(QStringLiteral(R"(^md[0-9a-f]{5,}\$([a-z0-9_-]+)\$)"));
    if (!method.contains(QLatin1Char('$')))
        return {};
    if (const auto match = handler.match(method); match.hasMatch())
        return match.captured(1);
    return merged.match(method).captured(1);
}

bool readFrame(QStringView raw, Frame* into)
{
    const QStringView line = raw.trimmed();
    if (!line.startsWith(QLatin1String("at ")))
        return false;
    const qsizetype open = line.indexOf(QLatin1Char('('));
    if (open < 0)
        return false;
    QString name = line.mid(3, open - 3).toString();
    // "Foo$$Lambda/0x000001f4a1c2.run": the number is another one at every start.
    static const QRegularExpression address(QStringLiteral(R"(/0x[0-9a-fA-F]+)"));
    name.remove(address);
    // What stands before the class: "TRANSFORMER/create@6.0.4/", "knot//", "java.base/".
    const qsizetype slash = name.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0) {
        static const QRegularExpression layer(QStringLiteral(R"((?:^|/)([a-z0-9_-]+)@[^/]*/?$)"));
        const QString before = name.left(slash);
        if (before.startsWith(QLatin1String("TRANSFORMER/")))
            into->mod = layer.match(before).captured(1);
        name = name.mid(slash + 1);
    }
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0)
        return false;
    into->owner = name.left(dot);
    into->method = name.mid(dot + 1);
    if (const QString told = modInMethod(into->method); !told.isEmpty())
        into->mod = told;
    // "~[sodium-fabric-0.6.0.jar:?]" and "~[create-1.21.1-6.0.4.jar%23300!/:6.0.4]"
    static const QRegularExpression jar(QStringLiteral(R"(\[([^\]%!:]+\.jar))"));
    into->jar = jar.match(line.mid(open).toString()).captured(1).trimmed();
    return true;
}

// Where the last crash in a text begins, or -1.
qsizetype crashStart(const QString& text)
{
    // The report itself, wherever it stands: a log carries it too.
    qsizetype report = text.lastIndexOf(QLatin1String("---- Minecraft Crash Report ----"));
    qsizetype description = text.indexOf(QLatin1String("Description: "), std::max<qsizetype>(0, report));
    if (report < 0)
        description = text.startsWith(QLatin1String("Description: ")) ? 0 : text.lastIndexOf(QLatin1String("\nDescription: "));
    if (description >= 0) {
        const qsizetype end = text.indexOf(QLatin1Char('\n'), description + 1);
        return end < 0 ? -1 : end + 1;
    }
    qsizetype last = -1;
    for (const char* mark : { "Exception in thread \"main\"", "Reported exception thrown!", "/FATAL]", "Encountered an unexpected exception",
                              "Could not execute entrypoint stage", "Unreported exception thrown!" })
        last = std::max(last, text.lastIndexOf(QLatin1String(mark)));
    if (last < 0)
        return -1;
    // From the start of that line: "Exception in thread" has the error behind it.
    return text.lastIndexOf(QLatin1Char('\n'), last) + 1;
}

bool startsWithAny(const QString& owner, const QStringList& prefixes)
{
    return std::any_of(prefixes.cbegin(), prefixes.cend(), [&owner](const QString& prefix) { return owner.startsWith(prefix); });
}

}  // namespace

bool isGame(const QString& owner)
{
    static const QStringList own{ QStringLiteral("net.minecraft."), QStringLiteral("com.mojang.") };
    // Names without a package are Minecraft's before 1.14, scrambled.
    return !owner.contains(QLatin1Char('.')) || startsWithAny(owner, own);
}

namespace {

bool isLoader(const QString& owner)
{
    static const QStringList own{ QStringLiteral("net.fabricmc.loader."), QStringLiteral("net.fabricmc.api."),  QStringLiteral("org.quiltmc.loader."),
                                  QStringLiteral("net.neoforged."),       QStringLiteral("net.minecraftforge."), QStringLiteral("cpw.mods.") };
    return startsWithAny(owner, own);
}

}  // namespace

bool isPlatform(const QString& owner)
{
    static const QStringList shared{
        QStringLiteral("java."),          QStringLiteral("javax."),          QStringLiteral("jdk."),         QStringLiteral("sun."),
        QStringLiteral("com.sun."),       QStringLiteral("org.spongepowered.asm."), QStringLiteral("com.llamalad7.mixinextras."),
        QStringLiteral("org.lwjgl."),     QStringLiteral("io.netty."),       QStringLiteral("it.unimi.dsi."), QStringLiteral("com.google."),
        QStringLiteral("org.apache."),    QStringLiteral("org.slf4j."),      QStringLiteral("org.joml."),    QStringLiteral("org.objectweb.asm."),
        QStringLiteral("oshi."),          QStringLiteral("com.sun.jna."),    QStringLiteral("kotlin."),      QStringLiteral("kotlinx."),
        QStringLiteral("scala."),         QStringLiteral("org.multimc."),    QStringLiteral("org.prismlauncher."),
        QStringLiteral("io.github.portal_launcher."), QStringLiteral("net.minecraft.launchwrapper.")
    };
    return isGame(owner) || isLoader(owner) || startsWithAny(owner, shared);
}

QList<Trace> crashIn(const QString& text)
{
    QList<Trace> out;
    qsizetype at = crashStart(text);
    if (at < 0)
        return out;
    const QStringView all(text);
    // What Java tidied up on the way to the crash ("Suppressed:") did not cause it.
    bool aside = false;
    for (int i = 0; i < kMostLines && at < all.size(); ++i) {
        const Line line = lineFrom(all, at);
        at = line.next;
        const QStringView plain = withoutStamp(line.text);
        const QStringView said = plain.trimmed();
        if (said.startsWith(QLatin1String("A detailed walkthrough")) || said.startsWith(QLatin1String("-- ")))
            break;
        if (said.startsWith(QLatin1String("Suppressed:"))) {
            aside = true;
            continue;
        }
        Frame frame;
        if (readFrame(plain, &frame)) {
            if (!aside && !out.isEmpty()) {
                frame.at = line.at;
                out.last().frames.append(frame);
            }
            continue;
        }
        if (said.startsWith(QLatin1String("Caused by:"))) {
            // One inside a suppressed error stands further in.
            if (aside && plain.startsWith(QLatin1Char('\t')))
                continue;
            aside = false;
            Trace trace;
            trace.at = line.at;
            if (readHead(said, &trace))
                out.append(trace);
            continue;
        }
        const bool begun = !out.isEmpty() && !out.last().frames.isEmpty();
        if (!begun) {
            // The first line that names an error is the crash. What follows until its lines is the rest of its message.
            Trace trace;
            trace.at = line.at;
            if (out.isEmpty() && readHead(said, &trace))
                out.append(trace);
            continue;
        }
        // "... 42 more", then either another cause or the end.
        if (said.startsWith(QLatin1String("...")) || aside)
            continue;
        // An empty line, or the log going on about something else. The message of a cause can take several lines.
        if (said.isEmpty() || plain.size() != line.text.size())
            break;
    }
    return out;
}

QString folderOf(const QString& owner)
{
    QStringList parts = owner.split(QLatin1Char('.'));
    parts.removeLast();
    return parts.mid(0, ::Runtime::CodeFolderDepth).join(QLatin1Char('/'));
}

Owners::Owners(const QList<::Runtime::ModFile>& mods) : m_mods(mods)
{
    for (const ::Runtime::ModFile& mod : mods) {
        QHash<QString, QString>& into = mod.on ? m_on : m_off;
        for (const QString& folder : mod.says.packages) {
            const auto there = into.find(folder);
            if (there == into.end())
                into.insert(folder, mod.fileName);
            else if (*there != mod.fileName)
                there->clear();
        }
    }
}

QString Owners::ofClass(const QString& owner) const
{
    if (isPlatform(owner))
        return {};
    const QString folder = folderOf(owner);
    if (folder.isEmpty())
        return {};
    // One that is off now may have been on when it happened, but only when nothing that is on fits.
    if (const auto on = m_on.constFind(folder); on != m_on.cend())
        return *on;
    return m_off.value(folder);
}

QString Owners::ofName(const QString& name) const
{
    if (name.isEmpty())
        return {};
    const QStringList found = PortalSocial::suspectFiles({ name }, m_mods);
    return found.size() == 1 ? found.constFirst() : QString();
}

QString Owners::of(const Frame& frame) const
{
    if (!frame.mod.isEmpty()) {
        if (const QString file = ofName(frame.mod); !file.isEmpty())
            return file;
    }
    if (isPlatform(frame.owner))
        return {};
    if (!frame.jar.isEmpty()) {
        if (const QString file = ofName(frame.jar); !file.isEmpty())
            return file;
    }
    return ofClass(frame.owner);
}

const ::Runtime::ModSays* Owners::saysOf(const QString& file) const
{
    for (const ::Runtime::ModFile& mod : m_mods) {
        if (mod.fileName != file)
            continue;
        for (const QList<::Runtime::ModSays>& list : mod.says.mods) {
            if (!list.isEmpty())
                return &list.constFirst();
        }
    }
    return nullptr;
}

QString Owners::nameOf(const QString& file) const
{
    const ::Runtime::ModSays* says = saysOf(file);
    return !says ? file : says->name.isEmpty() ? ::Runtime::modTitle(says->id) : says->name;
}

QString Owners::idOf(const QString& file) const
{
    const ::Runtime::ModSays* says = saysOf(file);
    return says ? says->id : QString();
}

QString Owners::versionOf(const QString& file) const
{
    const ::Runtime::ModSays* says = saysOf(file);
    // Forge's own word for "the version is in the manifest".
    return says && !says->version.startsWith(QLatin1Char('$')) ? says->version : QString();
}

bool Owners::passesOn(const QString& file) const
{
    static const QSet<QString> ids{ QStringLiteral("fabric-api"),    QStringLiteral("fabric"),           QStringLiteral("fabric_api"),
                                    QStringLiteral("quilted_fabric_api"), QStringLiteral("architectury"), QStringLiteral("fabric-language-kotlin"),
                                    QStringLiteral("kotlinforforge"), QStringLiteral("forgified_fabric_api") };
    return ids.contains(idOf(file).toLower());
}

namespace {

// Ids a loader writes into its lines without them being anybody's mod.
bool isPlatformId(const QString& id)
{
    static const QSet<QString> ids{ QStringLiteral("minecraft"), QStringLiteral("neoforge"),    QStringLiteral("forge"),        QStringLiteral("fml_loader"),
                                    QStringLiteral("fmlcore"),   QStringLiteral("fml"),         QStringLiteral("fabricloader"), QStringLiteral("quilt_loader"),
                                    QStringLiteral("mixinextras"), QStringLiteral("javafmllanguage"), QStringLiteral("lowcodelanguage"), QStringLiteral("mclanguage") };
    return ids.contains(id.toLower());
}

}  // namespace

Place placeOf(const QList<Trace>& crash, const Owners& owners)
{
    Place helper;
    for (auto trace = crash.crbegin(); trace != crash.crend(); ++trace) {
        for (const Frame& frame : trace->frames) {
            const QString file = owners.of(frame);
            if (file.isEmpty()) {
                // The line names a mod this folder does not have by that id: still the best there is, but only the loader's
                // or the mixin's own word counts.
                if (frame.mod.isEmpty() || isPlatformId(frame.mod))
                    continue;
                return { owners.isEmpty() ? frame.jar : QString(), frame.mod, frame.at };
            }
            const Place here{ file, owners.nameOf(file), frame.at };
            if (!owners.passesOn(file))
                return here;
            if (helper.file.isEmpty())
                helper = here;
        }
    }
    return helper;
}

QString missingName(const QString& error, const QString& message)
{
    const QString kind = error.section(QLatin1Char('.'), -1);
    static const QSet<QString> kinds{ QStringLiteral("NoSuchMethodError"), QStringLiteral("NoSuchFieldError"), QStringLiteral("NoClassDefFoundError"),
                                      QStringLiteral("ClassNotFoundException"), QStringLiteral("AbstractMethodError") };
    if (!kinds.contains(kind) || message.startsWith(QLatin1String("Could not initialize class")))
        return {};
    if (kind == QLatin1String("AbstractMethodError")) {
        // "Receiver class net.foo.Bar does not define or inherit an implementation of the resolved method 'void baz()' of ..."
        static const QRegularExpression resolved(QStringLiteral(R"(of the resolved method '(?:abstract )?(?:[\w.$\[\]]+ )?([\w$]+)\(.*?' of (?:interface|abstract class) ([\w.$]+))"));
        const auto match = resolved.match(message);
        return match.hasMatch() ? match.captured(2) + QLatin1Char('.') + match.captured(1) : QString();
    }
    // "'void net.foo.Bar.baz(int)'", "net.foo.Bar.baz(I)V", "net/foo/Bar", "Class net.foo.Bar does not have member field 'int FOO'"
    static const QRegularExpression field(QStringLiteral(R"(^Class ([\w.$]+) does not have member field '(?:\S+ )?([\w$]+)')"));
    if (const auto match = field.match(message); match.hasMatch())
        return match.captured(1) + QLatin1Char('.') + match.captured(2);
    static const QRegularExpression quoted(QStringLiteral(R"(^'(?:[\w.$\[\]<>?,]+ )*([\w.$/]+(?:\.<init>)?)\()"));
    if (const auto match = quoted.match(message); match.hasMatch())
        return match.captured(1);
    static const QRegularExpression plain(QStringLiteral(R"(^([\w.$/]+(?:<init>)?))"));
    return plain.match(message).captured(1).replace(QLatin1Char('/'), QLatin1Char('.'));
}

Missing missingIn(const QList<Trace>& crash, const Owners& owners)
{
    Missing out;
    for (auto trace = crash.crbegin(); trace != crash.crend(); ++trace) {
        const QString what = missingName(trace->error, trace->message);
        if (what.isEmpty())
            continue;
        const QString kind = trace->error.section(QLatin1Char('.'), -1);
        const bool wholeClass = kind == QLatin1String("NoClassDefFoundError") || kind == QLatin1String("ClassNotFoundException");
        out.found = true;
        out.what = what;
        // An old NoSuchFieldError gives the field alone.
        out.owner = wholeClass ? what : what.contains(QLatin1Char('.')) ? what.section(QLatin1Char('.'), 0, -2) : QString();
        out.at = trace->at;
        // The class loader's lines stand above the one that asked.
        const QList<Frame>& lines = trace->frames;
        const auto asker = std::find_if(lines.cbegin(), lines.cend(), [&](const Frame& frame) {
            return !frame.mod.isEmpty() || isGame(frame.owner) || (!isPlatform(frame.owner) && !owners.passesOn(owners.of(frame)));
        });
        if (asker != lines.cend()) {
            out.askedBy = owners.of(*asker);
            out.askedByName = !out.askedBy.isEmpty() ? owners.nameOf(out.askedBy) : isPlatformId(asker->mod) ? QString() : asker->mod;
        }
        if (kind == QLatin1String("AbstractMethodError")) {
            // Here the class that lacks it is the one that is out of date, not the one that called.
            static const QRegularExpression receiver(QStringLiteral(R"(^Receiver class ([\w.$]+))"));
            const QString file = owners.ofClass(receiver.match(trace->message).captured(1));
            if (!file.isEmpty()) {
                out.askedBy = file;
                out.askedByName = owners.nameOf(file);
            }
        }
        out.ofGame = !out.owner.isEmpty() && isGame(out.owner);
        out.ofLoader = isLoader(out.owner);
        out.askedOf = out.ofGame || out.ofLoader ? QString() : owners.ofClass(out.owner);
        // A mod that is missing a piece of itself says nothing about another one.
        if (out.askedOf == out.askedBy)
            out.askedOf.clear();
        out.askedOfName = out.askedOf.isEmpty() ? QString() : owners.nameOf(out.askedOf);
        return out;
    }
    return out;
}

QString plainFrame(const Frame& frame)
{
    static const QRegularExpression made(QStringLiteral(R"(\$(?:[a-z]{3}[0-9]{3}|[0-9]+)(?=\$|$))"));
    static const QRegularExpression merged(QStringLiteral(R"(^md[0-9a-f]{5,}\$)"));
    static const QRegularExpression accessor(QStringLiteral(R"((Accessor|Proxy)[0-9]+)"));
    QString owner = frame.owner;
    if (const qsizetype lambda = owner.indexOf(QLatin1String("$$Lambda")); lambda >= 0)
        owner = owner.left(lambda) + QLatin1String("$$Lambda");
    owner.replace(accessor, QStringLiteral("\\1"));
    QString method = frame.method;
    method.replace(merged, QStringLiteral("md$"));
    method.remove(made);
    return owner + QLatin1Char('.') + method;
}

QString signature(const QString& kind, const QString& mod, const QList<Trace>& crash)
{
    QStringList parts{ kind, mod.toLower() };
    if (!crash.isEmpty()) {
        const Trace& deepest = crash.constLast();
        parts.append(deepest.error);
        QStringList named;
        QStringList others;
        for (auto trace = crash.crbegin(); trace != crash.crend() && named.size() < 3; ++trace) {
            for (const Frame& frame : trace->frames) {
                QStringList& into = isPlatform(frame.owner) && frame.mod.isEmpty() ? others : named;
                if (into.size() < 3)
                    into.append(plainFrame(frame));
            }
        }
        // A crash with nobody's mod in it is told apart by Minecraft's own lines.
        parts += named.isEmpty() ? others : named;
    }
    return parts.join(QLatin1Char('|')).left(600);
}

}  // namespace CrashTrace
