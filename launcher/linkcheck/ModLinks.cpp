// SPDX-License-Identifier: GPL-3.0-only
#include "ModLinks.h"

#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <array>

#include "ZipWalk.h"

namespace LinkCheck {

namespace {

constexpr int DEEPEST = 4;

// Java's own, the game's and the loaders'. What these have depends on what the loader does to them at the start, so the
// files cannot say. A mod for two loaders also carries calls for the one that is not there.
bool notOurs(QByteArrayView owner)
{
    static constexpr std::array<const char*, 14> THEIRS{ "java/", "javax/", "jdk/", "sun/", "com/sun/", "net/minecraft/", "com/mojang/",
                                                         "net/fabricmc/", "org/quiltmc/", "net/minecraftforge/", "net/neoforged/",
                                                         "cpw/mods/", "org/spongepowered/", "kotlin/" };
    return std::any_of(THEIRS.cbegin(), THEIRS.cend(), [owner](const char* start) { return owner.startsWith(QByteArrayView(start)); });
}

const Mark OBJECT = markOf("java/lang/Object");
const Mark ENUM = markOf("java/lang/Enum");
const Mark RECORD = markOf("java/lang/Record");

// What every object can do, whichever class it is asked through.
const QSet<Mark>& everyones()
{
    static const QSet<Mark> marks{
        markOf(false, "getClass", "()Ljava/lang/Class;"), markOf(false, "hashCode", "()I"),
        markOf(false, "equals", "(Ljava/lang/Object;)Z"), markOf(false, "toString", "()Ljava/lang/String;"),
        markOf(false, "clone", "()Ljava/lang/Object;"),   markOf(false, "notify", "()V"),
        markOf(false, "notifyAll", "()V"),                markOf(false, "wait", "()V"),
        markOf(false, "wait", "(J)V"),                    markOf(false, "wait", "(JI)V"),
        markOf(false, "finalize", "()V"),
    };
    return marks;
}

struct Found {
    JarLinks* out;
    QHash<std::pair<Mark, Mark>, Ask> asks;
    // What its mixins put into classes of others is there once the game runs.
    QSet<Mark> mixedIn;
};

void readInto(QByteArrayView zip, Found* found, int depth)
{
    QByteArray room;
    QByteArray inner;
    const bool whole = walkZip(zip, [&](const ZipFile& file) {
        if (file.name.endsWith(QByteArrayView(".jar")) && depth < DEEPEST) {
            if (const QByteArrayView bytes = file.read(&inner); !bytes.isEmpty())
                readInto(bytes, found, depth + 1);
            else
                found->out->whole = false;
            return true;
        }
        // What is in META-INF is for a newer Java than the game may have, and is there a second time.
        if (!file.name.endsWith(QByteArrayView(".class")) || file.name.startsWith(QByteArrayView("META-INF/")))
            return true;
        const QByteArrayView bytes = file.read(&room);
        QByteArrayView name;
        Shape shape;
        std::vector<std::pair<Asked, Ask>> here;
        if (bytes.isEmpty() || !readClass(bytes, &name, &shape, [&](const Asked& asked) {
                if (!notOurs(asked.owner))
                    here.push_back({ asked, { markOf(asked.owner), markOf(asked.field, asked.name, asked.type), 0 } });
            })) {
            found->out->whole = false;
            return true;
        }
        if (name.contains(QByteArrayView("mixin"))) {
            for (const Mark member : shape.members)
                found->mixedIn.insert(member);
        }
        for (auto& [asked, ask] : here) {
            const std::pair<Mark, Mark> key{ ask.owner, ask.member };
            if (found->asks.contains(key))
                continue;
            ask.words = static_cast<quint32>(found->out->words.size());
            found->out->words.append(asked.owner).append('\0').append(asked.name).append('\0').append(name).append('\0');
            found->asks.insert(key, ask);
        }
        Shape& kept = found->out->classes[markOf(name)];
        if (kept.members.empty() && !kept.above) {
            kept = std::move(shape);
        } else {
            // The same library in two versions. The loader picks one and nobody knows which, so both count.
            kept.members.insert(kept.members.end(), shape.members.cbegin(), shape.members.cend());
            std::sort(kept.members.begin(), kept.members.end());
            kept.faces.insert(kept.faces.end(), shape.faces.cbegin(), shape.faces.cend());
        }
        return true;
    });
    if (!whole)
        found->out->whole = false;
}

QString dotted(const char* text)
{
    return QString::fromUtf8(text).replace(QLatin1Char('/'), QLatin1Char('.'));
}

}  // namespace

Jar readJar(const QString& path)
{
    auto out = std::make_shared<JarLinks>();
    out->file = QFileInfo(path).fileName();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() == 0)
        return out;
    QByteArray copy;
    QByteArrayView bytes;
    if (const uchar* there = file.map(0, file.size()))
        bytes = QByteArrayView(there, file.size());
    else
        bytes = copy = file.readAll();
    out->whole = true;
    Found found{ out.get(), {}, {} };
    readInto(bytes, &found, 0);
    for (const Ask& ask : std::as_const(found.asks)) {
        if (!out->classes.contains(ask.owner) && !found.mixedIn.contains(ask.member))
            out->asks.push_back(ask);
    }
    return out;
}

QList<Jar> readJars(const QStringList& paths, const std::atomic_bool* stop)
{
    std::vector<Jar> read(static_cast<size_t>(paths.size()));
    std::atomic_int next{ 0 };
    QThreadPool pool;
    const int threads = std::clamp(QThread::idealThreadCount() / 2, 1, 6);
    pool.setMaxThreadCount(threads);
    pool.setThreadPriority(QThread::LowPriority);
    for (int t = 0; t < threads; t++) {
        pool.start([&] {
            for (int i = next.fetch_add(1); i < paths.size() && !(stop && stop->load(std::memory_order_relaxed)); i = next.fetch_add(1))
                read[static_cast<size_t>(i)] = readJar(paths.at(i));
        });
    }
    pool.waitForDone();
    QList<Jar> out;
    for (Jar& jar : read) {
        if (jar)
            out.append(std::move(jar));
    }
    return out;
}

QList<Gap> gapsIn(const QList<Jar>& jars)
{
    // A class can be in more than one jar. It has what any of them gives it.
    QHash<Mark, QList<std::pair<const JarLinks*, const Shape*>>> all;
    for (const Jar& jar : jars) {
        for (auto it = jar->classes.cbegin(); it != jar->classes.cend(); ++it)
            all[it.key()].append({ jar.get(), &it.value() });
    }
    enum class Has { Yes, No, Unknown };
    const auto look = [&all](auto&& self, Mark owner, Mark member, int depth) -> Has {
        if (owner == 0 || owner == OBJECT)
            return Has::No;
        const auto there = all.constFind(owner);
        if (there == all.cend() || depth > 40)
            return Has::Unknown;
        Has answer = Has::No;
        for (const auto& [jar, shape] : *there) {
            if (shape->has(member))
                return Has::Yes;
            const auto further = [&](Mark one) {
                const Has above = self(self, one, member, depth + 1);
                if (above == Has::Unknown)
                    answer = Has::Unknown;
                return above == Has::Yes;
            };
            if (further(shape->above) || std::any_of(shape->faces.cbegin(), shape->faces.cend(), further))
                return Has::Yes;
        }
        return answer;
    };
    QMap<std::pair<QString, QString>, Gap> found;
    for (const Jar& jar : jars) {
        for (const Ask& ask : jar->asks) {
            const auto there = all.constFind(ask.owner);
            if (there == all.cend() || everyones().contains(ask.member))
                continue;
            if (std::any_of(there->cbegin(), there->cend(), [](const auto& one) { return !one.first->whole; }))
                continue;
            if (look(look, ask.owner, ask.member, 0) != Has::No)
                continue;
            const char* owner = jar->words.constData() + ask.words;
            const char* name = owner + qstrlen(owner) + 1;
            const char* asker = name + qstrlen(name) + 1;
            Gap& gap = found[{ jar->file, there->first().first->file }];
            gap.from = jar->file;
            gap.to = there->first().first->file;
            gap.missing.append({ dotted(owner), QString::fromUtf8(name), dotted(asker) });
        }
    }
    QList<Gap> out = found.values();
    for (Gap& gap : out)
        std::sort(gap.missing.begin(), gap.missing.end(), [](const Gap::Missing& a, const Gap::Missing& b) { return a.key() < b.key(); });
    return out;
}

QList<Gap> newGaps(const QList<Gap>& before, const QList<Gap>& after, const QHash<QString, QString>& renamed)
{
    QSet<QString> old;
    for (const Gap& gap : before) {
        for (const Gap::Missing& one : gap.missing)
            old.insert(gap.from + QLatin1Char('\n') + one.key());
    }
    QList<Gap> out;
    for (Gap gap : after) {
        const QString from = renamed.value(gap.from, gap.from);
        gap.missing.removeIf([&](const Gap::Missing& one) { return old.contains(from + QLatin1Char('\n') + one.key()); });
        if (!gap.missing.isEmpty())
            out.append(gap);
    }
    return out;
}

QList<Gap> seenIn(const QList<Gap>& gaps, const QString& log)
{
    static const QRegularExpression line(QStringLiteral("NoSuch(?:Method|Field)Error: ([^\\r\\n]+)"));
    QStringList said;
    for (auto it = line.globalMatch(log); it.hasNext();)
        said.append(it.next().captured(1));
    if (said.isEmpty())
        return {};
    QList<Gap> out;
    for (Gap gap : gaps) {
        gap.missing.removeIf([&said](const Gap::Missing& one) {
            // "'java.util.Set a.b.C.name()'", and for a field only its name on an older Java.
            const QString call = one.key() + QLatin1Char('(');
            return std::none_of(said.cbegin(), said.cend(), [&](const QString& text) { return text.contains(call) || text.contains(one.owner + QLatin1Char(' ')) || text.endsWith(QLatin1Char(' ') + one.key()) || text == one.name; });
        });
        if (!gap.missing.isEmpty())
            out.append(gap);
    }
    return out;
}

}  // namespace LinkCheck
