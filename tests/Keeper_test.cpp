// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Three PCs, the service and a power cut in one program. What it is about: whatever happens, a world is out to one PC
 *  at a time, there is one line of saves, and nobody's evening is gone.
 */
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <map>
#include <memory>
#include <tuple>

#include "FakeGoogle.h"
#include "GZip.h"
#include "portalaccount/Keeper.h"
#include "worldspace/Nbt.h"
#include "worldspace/PackTighter.h"
#include "worldspace/WorldFiles.h"

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#include <share.h>
#endif

using namespace PortalAccount;
using WorldSpace::Nbt;
using Is = WorldCard::Is;

namespace {

const QString kAnn = QStringLiteral("11111111222233334444555555555555");
const QString kMia = QStringLiteral("aaaaaaaabbbbccccddddeeeeeeeeeeee");
const QString kTom = QStringLiteral("99999999888877776666555555555555");

QString nameOf(const QString& id)
{
    return id == kAnn ? "Ann" : id == kMia ? "Mia" : id == kTom ? "Tom" : "Somebody";
}

// The rules of src/keeps.ts, as far as launchers meet them. That file has its own tests.
class FakeService {
   public:
    struct Entry {
        int number = 0;
        QString mark, who;
        double at = 0;
    };
    struct World {
        QString id, owner, name, holder, device, random;
        QJsonObject game;
        int turn = 0;
        double bytes = 0;
        QPointer<QObject> line;
        QList<Entry> saves;
        QMap<QString, std::pair<bool, bool>> people;  // carries, agreed
        QMap<QString, std::pair<QString, int>> copies;  // device, its account and number
        QString print;
        QMap<QString, std::tuple<QString, QString, QString>> places;  // device, its account, mark and word
        QList<Entry> aside;
    };
    struct Line {
        QPointer<QObject> host;
        QString account, device, id;
        std::function<void(const QJsonObject&)> tell;
    };
    std::map<QString, World> worlds;
    QList<Line> lines;
    // Answers that never arrive, by what was asked.
    QStringList lost;
    // Questions that never arrive.
    QStringList unheard;
    QStringList asked;
    int nextLine = 1;

    bool connected(const QString& account, const QString& device) const
    {
        return std::any_of(lines.begin(), lines.end(), [&](const Line& one) { return one.account == account && one.device == device; });
    }
    QJsonObject shown(const World& w, const QString& me) const
    {
        const bool owner = w.owner == me;
        const auto mine = w.people.value(me);
        const bool in = owner || mine.second;
        QJsonArray people, copies;
        for (auto it = w.people.begin(); it != w.people.end(); ++it) {
            if (it.key() == me || owner || (in && it->second))
                people.append(QJsonObject{ { "id", it.key() }, { "name", nameOf(it.key()) }, { "may", it->first ? "carry" : "play" }, { "agreed", it->second } });
        }
        for (auto it = w.copies.begin(); it != w.copies.end(); ++it)
            copies.append(QJsonObject{ { "id", it->first }, { "number", it->second } });
        QJsonObject out{ { "id", w.id }, { "name", w.name }, { "game", w.game }, { "owner", QJsonObject{ { "id", w.owner }, { "name", nameOf(w.owner) } } },
                         { "may", owner ? "owner" : mine.first && mine.second ? "carry" : "play" },
                         { "offered", owner || mine.second ? QJsonValue() : QJsonValue(mine.first ? "carry" : "play") }, { "people", people }, { "turn", w.turn } };
        if (in) {
            const Entry& last = w.saves.constLast();
            out["out"] = w.holder.isEmpty() ? QJsonValue()
                                            : QJsonObject{ { "id", w.holder }, { "name", nameOf(w.holder) }, { "since", 1 }, { "connected", connected(w.holder, w.device) },
                                                           { "heard", 1 }, { "device", w.holder == me ? QJsonValue(w.device) : QJsonValue() } };
            out["save"] = QJsonObject{ { "number", last.number }, { "mark", last.mark }, { "bytes", w.bytes }, { "by", last.who }, { "byName", nameOf(last.who) }, { "at", last.at } };
            out["copies"] = copies;
            out["print"] = w.print;
            out["placed"] = std::any_of(w.places.begin(), w.places.end(), [&](const auto& one) { return std::get<1>(one) == last.mark; });
            if (owner && !w.aside.isEmpty())
                out["aside"] = QJsonArray{ QJsonObject{ { "batch", 1 }, { "saves", w.aside.size() }, { "at", w.aside.constLast().at } } };
        }
        return out;
    }
    void changed(const World& w)
    {
        for (const Line& one : QList<Line>(lines)) {
            if (one.account == w.owner || w.people.contains(one.account))
                one.tell({ { "t", "keep" }, { "world", shown(w, one.account) } });
        }
    }
    // The others hear it when the line of whoever has a world is gone.
    void hungUp(QObject* host)
    {
        const Line* line = lineOf(host);
        if (!line)
            return;
        const QString account = line->account;
        const QString device = line->device;
        lines.removeIf([host](const Line& one) { return one.host == host; });
        for (const auto& [id, w] : worlds) {
            if (w.holder == account && w.device == device)
                changed(w);
        }
    }
    Line* lineOf(QObject* host)
    {
        const auto it = std::find_if(lines.begin(), lines.end(), [&](const Line& one) { return one.host == host; });
        return it == lines.end() ? nullptr : &*it;
    }
    static Reply no(const QString& code) { return { false, 409, code, code, {}, 0 }; }
    static Reply yes(const QJsonObject& body = {}) { return { true, 200, {}, {}, body, 0 }; }

    Reply say(QObject* host, const QString& me, const QJsonObject& m)
    {
        const QString t = m["t"].toString();
        asked.append(t);
        Line* line = lineOf(host);
        if (t == "keep.list") {
            line->device = m["device"].toString();
            QJsonArray all;
            for (const auto& [id, w] : worlds) {
                if (w.owner == me || w.people.contains(me))
                    all.append(shown(w, me));
            }
            return yes({ { "worlds", all } });
        }
        const QString id = m["world"].toString();
        if (t == "keep.start") {
            if (!worlds.contains(id)) {
                World w;
                w.id = id;
                w.owner = me;
                w.name = m["name"].toString();
                w.game = m["game"].toObject();
                w.saves.append(Entry{ 1, m["mark"].toString(), me, 1000.0 });
                w.copies.insert(line->device, { me, 1 });
                worlds.insert_or_assign(id, w);
            }
            changed(worlds[id]);
            return yes({ { "world", shown(worlds[id], me) } });
        }
        const auto at = worlds.find(id);
        if (at == worlds.end() || !(at->second.owner == me || at->second.people.contains(me)))
            return no("no_world");
        World& w = at->second;
        const bool carries = w.owner == me || (w.people.value(me).first && w.people.value(me).second);
        if (t == "keep.let") {
            w.people.insert(m["who"].toString(), { m["may"].toString() == "carry", false });
        } else if (t == "keep.agree") {
            w.people[me].second = true;
        } else if (t == "keep.unlet") {
            const QString who = m["who"].toString();
            w.people.remove(who);
            if (w.holder == who)
                w.holder.clear();
            for (const Line& one : QList<Line>(lines)) {
                if (one.account == who)
                    one.tell({ { "t", "keep.gone" }, { "world", id }, { "why", "removed" } });
            }
        } else if (t == "keep.end") {
            const World was = w;
            worlds.erase(at);
            for (const Line& one : QList<Line>(lines)) {
                if (one.account == was.owner || was.people.contains(one.account))
                    one.tell({ { "t", "keep.gone" }, { "world", id }, { "why", "ended" } });
            }
            return yes();
        } else if (!carries) {
            return no("no_world");
        } else if (t == "keep.take") {
            if (!w.holder.isEmpty())
                return w.holder == me && w.random == m["random"].toString() ? yes({ { "turn", w.turn }, { "number", w.saves.constLast().number } }) : no("out");
            if (w.turn != m["turn"].toInt() || w.saves.constLast().mark != m["mark"].toString())
                return no("behind");
            w.turn++;
            w.holder = me;
            w.device = line->device;
            w.random = m["random"].toString();
            changed(w);
            return yes({ { "turn", w.turn }, { "number", w.saves.constLast().number } });
        } else if (t == "keep.here") {
            if (w.holder != me || w.random != m["random"].toString())
                return no("over");
            return yes({ { "turn", w.turn } });
        } else if (t == "keep.leave") {
            if (w.holder == me && w.random == m["random"].toString())
                w.holder.clear();
        } else if (t == "keep.back") {
            for (const Entry& one : std::as_const(w.saves)) {
                if (one.mark == m["mark"].toString())
                    return yes({ { "number", one.number } });
            }
            if (w.holder != me || w.random != m["random"].toString())
                return no("over");
            if (m["before"].toString() != w.saves.constLast().mark || m["number"].toInt() != w.saves.constLast().number + 1)
                return no("not_next");
            w.saves.append(Entry{ m["number"].toInt(), m["mark"].toString(), me, 1000.0 + m["number"].toInt() });
            w.copies.insert(line->device, { me, m["number"].toInt() });
            w.holder.clear();
            changed(w);
            return yes({ { "number", w.saves.constLast().number } });
        } else if (t == "keep.key") {
            if (w.print.isEmpty())
                w.print = m["print"].toString();
            changed(w);
            return yes({ { "print", w.print } });
        } else if (t == "keep.put") {
            if (!m.contains("place"))
                w.places.remove(line->device);
            else if (m["print"].toString() != w.print)
                return no("bad_request");
            else
                w.places.insert(line->device, { me, m["mark"].toString(), m["place"].toString() });
            changed(w);
            return yes({ { "newest", true } });
        } else if (t == "keep.places") {
            QJsonArray all;
            for (const auto& [who, mark, place] : std::as_const(w.places))
                all.append(QJsonObject{ { "number", 1 }, { "mark", mark }, { "place", place } });
            return yes({ { "print", w.print }, { "places", all } });
        } else if (t == "keep.undo") {
            if (!w.holder.isEmpty() || w.owner != me || w.turn != m["turn"].toInt() || w.aside.isEmpty())
                return no("gone");
            const int from = w.aside.constFirst().number;
            QList<Entry> cut;
            while (w.saves.constLast().number >= from)
                cut.prepend(w.saves.takeLast());
            w.saves += std::exchange(w.aside, cut);
            w.turn++;
            changed(w);
            return yes();
        } else if (t == "keep.without") {
            if (!w.holder.isEmpty() && connected(w.holder, w.device))
                return no("out");
            if (!m["lost"].toBool() && m["mark"].toString() != w.saves.constLast().mark
                && std::any_of(w.places.begin(), w.places.end(), [&](const auto& one) { return std::get<1>(one) == w.saves.constLast().mark; }))
                return no("placed");
            const auto from = std::find_if(w.saves.begin(), w.saves.end(), [&](const Entry& one) { return one.mark == m["mark"].toString(); });
            if (from == w.saves.end())
                return no("bad_world");
            w.aside = QList<Entry>(from + 1, w.saves.end());
            w.saves.erase(from + 1, w.saves.end());
            w.holder.clear();
            w.turn++;
            changed(w);
            return yes({ { "done", true } });
        } else if (t == "keep.line") {
            QJsonArray all;
            for (const Entry& one : std::as_const(w.saves))
                all.append(QJsonObject{ { "number", one.number }, { "mark", one.mark }, { "who", one.who }, { "at", one.at } });
            QJsonArray aside;
            for (const Entry& one : std::as_const(w.aside))
                aside.append(QJsonObject{ { "batch", 1 }, { "number", one.number }, { "mark", one.mark }, { "who", one.who }, { "at", one.at } });
            return yes({ { "line", all }, { "aside", aside } });
        } else if (t == "keep.have" || t == "keep.want") {
            if (t == "keep.have") {
                for (const Entry& one : std::as_const(w.saves)) {
                    if (one.mark == m["mark"].toString())
                        w.copies.insert(line->device, { me, one.number });
                }
                if (m["mark"].toString() != w.saves.constLast().mark)
                    return yes({ { "newest", false } });
            }
            for (const Line& one : QList<Line>(lines)) {
                if (one.account == w.owner || w.people.value(one.account).first)
                    one.tell({ { "t", t == "keep.have" ? "keep.have" : "keep.wanted" }, { "world", id }, { "mark", w.saves.constLast().mark }, { "who", me }, { "line", line->id }, { "key", m["key"] } });
            }
            return yes({ { "newest", true }, { "hidden", false } });
        } else if (t == "keep.signal") {
            for (const Line& one : QList<Line>(lines)) {
                if (one.id == m["line"].toString() && one.account == m["to"].toString() && one.id != line->id) {
                    one.tell({ { "t", "keep.signal" }, { "world", id }, { "who", me }, { "line", line->id }, { "link", m["link"] }, { "data", m["data"] } });
                    return yes();
                }
            }
            return no("away");
        }
        if (worlds.contains(id))
            changed(w);
        return yes();
    }
};

class Host : public KeeperHost {
   public:
    // `google`: this build offers it. `connected`: and this player said yes to it before.
    Host(FakeService* service, const QString& account, const QString& root, const FakeGoogle* google = nullptr, bool connected = false)
        : m_service(service), m_account(account), m_root(root)
    {
        if (google)
            m_drive = new GoogleDrive(&m_network, google->project(), { [this, connected] { return connected ? FakeGoogle::connectedAs(nameOf(m_account)) : QByteArray(); }, [](const QByteArray&) {} }, this);
    }
    GoogleDrive* drive() const override { return m_drive; }
    QString account() const override { return m_account; }
    QString device() const override { return m_account.first(20); }
    bool online() const override { return m_online; }
    bool offered() const override { return has; }
    void ask(QObject* ctx, const QJsonObject& message, const Callback& then) override
    {
        const auto answer = [ctx = QPointer<QObject>(ctx), then](const Reply& reply) {
            QTimer::singleShot(0, qApp, [ctx, then, reply] {
                if (ctx && then)
                    then(reply);
            });
        };
        if (!m_online)
            return answer({ false, 0, "offline", "", {}, 0 });
        if (m_service->unheard.contains(message["t"].toString()))
            return answer({ false, 0, "timeout", "", {}, 0 });
        const Reply reply = m_service->say(this, m_account, message);
        // It was heard, and the answer got lost.
        answer(m_service->lost.removeOne(message["t"].toString()) ? Reply{ false, 0, "timeout", "", {}, 0 } : reply);
    }
    QString notes() const override { return m_root + "/" + data; }
    QList<Instance> instances() const override { return { { name, m_root + "/pack", m_root + "/pack/minecraft", running } }; }
    Game gameOf(const QString&) const override { return Game::read({ { "name", "Pack" }, { "minecraft", minecraft }, { "loader", "fabric" }, { "loaderVersion", "0.16.9" } }); }
    std::function<WorldNeeds()> needsOf(const QString&) const override
    {
        WorldNeeds needs;
        needs.mods.minecraft = "1.21.1";
        needs.mods.loader = "fabric";
        needs.mods.loaderVersion = "0.16.9";
        needs.rules = rules;
        return [needs] { return needs; };
    }
    bool playing() const override { return running; }
    // The game of these tests is this program itself.
    std::function<bool(const QString& world)> opened() const override
    {
        return [](const QString& world) { return WorldSpace::lockOf(world) == WorldSpace::Lock::Held; };
    }

    void setOnline(bool on)
    {
        if (on == m_online)
            return;
        m_online = on;
        if (on)
            m_service->lines.append(FakeService::Line{ this, m_account, {}, QString::number(m_service->nextLine++), [this](const QJsonObject& m) {
                                         QTimer::singleShot(0, this, [this, m] {
                                             if (m_online)
                                                 emit heard(m);
                                         });
                                     } });
        else
            m_service->hungUp(this);
        emit lineChanged();
    }
    bool running = false;
    // What the service says it has.
    bool has = true;
    QString rules;
    QString name = "pack";
    QString data = "data";
    QString minecraft = "1.21.1";

   private:
    FakeService* m_service;
    QString m_account;
    QString m_root;
    bool m_online = false;
    QNetworkAccessManager m_network;
    GoogleDrive* m_drive = nullptr;
};

struct Pc {
    Pc(FakeService* service, const QString& account, const FakeGoogle* google = nullptr, bool connected = false) : service(service), account(account), google(google), connected(connected) { start(); }
    void start()
    {
        host = std::make_unique<Host>(service, account, dir.path(), google, connected);
        host->data = data;
        keeper = std::make_unique<Keeper>(host.get());
        started = std::make_unique<QSignalSpy>(keeper.get(), &Keeper::start);
        news = std::make_unique<QSignalSpy>(keeper.get(), &Keeper::news);
        host->setOnline(true);
    }
    // The power goes: nothing is said, nothing is finished.
    void cut()
    {
        host->setOnline(false);
        started.reset();
        news.reset();
        keeper.reset();
        host.reset();
    }
    Keeper::Shown card(const QString& world) const { return keeper->world(world).value_or(Keeper::Shown{}); }
    Is is(const QString& world) const { return card(world).card.is; }
    QString worlds() const { return dir.path() + "/pack/minecraft/saves"; }
    QString played() const { return worlds() + "/" + started->last().at(2).toString(); }
    // Minecraft opens the world that was started.
    void enter()
    {
        host->running = true;
        // The game makes it when it opens a world; it never travels.
        QFile file(played() + "/session.lock");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("\xe2\x98\x83");
        file.close();
        lock = std::make_unique<WorldSpace::WorldHold>(played());
        QVERIFY(lock->held());
        keeper->worldEntered(host->name);
    }
    // Another world of the same game, that nobody shared.
    QString ordinary() const
    {
        const QString world = worlds() + "/Alone";
        QDir().mkpath(world);
        for (const char* name : { "/level.dat", "/session.lock" }) {
            QFile file(world + name);
            if (file.open(QIODevice::WriteOnly))
                file.write("x");
        }
        return world;
    }
    void build(const QByteArray& what)
    {
        QFile file(played() + "/data/built.txt");
        QVERIFY(file.open(QIODevice::Append));
        file.write(what);
    }
    void leave()
    {
        lock.reset();
        keeper->worldLeft(host->name);
    }
    void quit(bool crashed = false)
    {
        lock.reset();
        host->running = false;
        keeper->gameStopped(host->name, crashed);
    }
    bool told(const QString& kind) const
    {
        return std::any_of(news->cbegin(), news->cend(), [&](const QList<QVariant>& one) { return one.first().toString() == kind; });
    }

    FakeService* service;
    QString account;
    const FakeGoogle* google;
    bool connected;
    QString data = "data";  // of this account alone
    QTemporaryDir dir;
    std::unique_ptr<Host> host;
    std::unique_ptr<Keeper> keeper;
    std::unique_ptr<QSignalSpy> started;
    std::unique_ptr<QSignalSpy> news;
    std::unique_ptr<WorldSpace::WorldHold> lock;
};

void put(const QString& path, const QByteArray& bytes)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}
QByteArray get(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
QByteArray level(qint64 seed = 7)
{
    QByteArray out;
    const auto text = [&out](const char* value) {
        char size[2];
        qToBigEndian<quint16>(static_cast<quint16>(qstrlen(value)), size);
        out.append(size, 2);
        out.append(value);
    };
    const auto tag = [&](Nbt::Type type, const char* name) {
        out.append(static_cast<char>(type));
        text(name);
    };
    tag(Nbt::Compound, "");
    tag(Nbt::Compound, "Data");
    tag(Nbt::String, "LevelName");
    text("Skyhold");
    tag(Nbt::Int, "DataVersion");
    char number[4];
    qToBigEndian<qint32>(3955, number);
    out.append(number, 4);
    tag(Nbt::Long, "RandomSeed");
    char land[8];
    qToBigEndian<qint64>(seed, land);
    out.append(land, 8);
    out.append('\0');
    out.append('\0');
    QByteArray packed;
    GZip::zip(out, packed);
    return packed;
}
void makeWorld(const QString& world)
{
    put(world + "/level.dat", level());
    put(world + "/data/built.txt", "a hut\n");
}
// Another program that has the file and lets nobody else near it.
class Held {
   public:
    explicit Held(const QString& path) : m_path(path)
    {
#ifdef Q_OS_WIN
        if (_wsopen_s(&m_file, reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), _O_RDONLY, _SH_DENYRW, 0) != 0)
            m_file = -1;
#else
        QFile::setPermissions(path, {});
#endif
    }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
    ~Held() { release(); }
    bool works() const { return !QFile(m_path).open(QIODevice::ReadOnly); }
    void release()
    {
#ifdef Q_OS_WIN
        if (m_file >= 0)
            _close(m_file);
        m_file = -1;
#else
        QFile::setPermissions(m_path, QFile::ReadOwner | QFile::WriteOwner);
#endif
    }

   private:
    QString m_path;
#ifdef Q_OS_WIN
    int m_file = -1;
#endif
};
// Every world among Minecraft's that holds this.
int worldsWith(const Pc& pc, const QByteArray& what)
{
    int out = 0;
    const auto folders = QDir(pc.worlds()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& one : folders)
        out += get(pc.worlds() + "/" + one + "/data/built.txt").contains(what) ? 1 : 0;
    return out;
}

}  // namespace

// A run in which all of them fail still has to end before it is cut off.
constexpr int kWait = 30000;

class KeeperTest : public QObject {
    Q_OBJECT

    // Ann shares Skyhold, and the others carry it on.
    QString shared(FakeService& service, Pc& ann, const QList<Pc*>& others)
    {
        makeWorld(ann.worlds() + "/Skyhold");
        if (!QTest::qWaitFor([&] { return ann.keeper->available(); }, kWait))
            return {};
        QString problem = "waiting";
        ann.keeper->share("pack", "Skyhold", "Skyhold", [&](const QString& said) { problem = said; });
        if (!QTest::qWaitFor([&] { return problem != "waiting"; }, kWait) || !problem.isEmpty()) {
            qWarning() << problem;
            return {};
        }
        const QString id = service.worlds.begin()->first;
        for (Pc* one : others) {
            QDir().mkpath(one->dir.path() + "/pack/minecraft/saves");
            ann.keeper->let(id, one->account, true, {});
            if (!QTest::qWaitFor([&] { return one->is(id) == Is::Offered && one->keeper->world(id); }, kWait))
                return {};
            one->keeper->agree(id, true, true, {});
            if (!QTest::qWaitFor([&] { return one->is(id) == Is::NoPlace; }, kWait))
                return {};
            one->keeper->setPlace(id, "pack", [](const QString& said) { QCOMPARE(said, QString()); });
        }
        if (!QTest::qWaitFor([&] { return ann.is(id) == Is::Free; }, kWait))
            return {};
        return id;
    }

    // One evening of whoever it is, with what they built.
    void plays(FakeService& service, Pc& pc, const QString& id, const QByteArray& what)
    {
        const qsizetype before = service.worlds[id].saves.size();
        const qsizetype starts = pc.started->size();
        pc.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(pc.started->size(), starts + 1, kWait);
        pc.enter();
        QTRY_COMPARE_WITH_TIMEOUT(pc.is(id), Is::Open, kWait);
        pc.build(what);
        pc.leave();
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].saves.size(), before + 1, kWait);
        pc.quit();
        QTRY_COMPARE_WITH_TIMEOUT(pc.is(id), Is::Free, kWait);
    }

   private slots:
    void initTestCase()
    {
        if (!PeerLink::supported())
            QSKIP("built without the connection library");
    }
    void cleanupTestCase() { PeerLink::endAll(); }

    // A service without shared worlds is asked nothing, and nothing of them is offered.
    void aServiceThatHasNone()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        ann.host->has = false;
        ann.host->setOnline(false);
        service.asked.clear();
        ann.host->setOnline(true);
        QVERIFY(!ann.keeper->available());
        QTest::qWait(500);
        QCOMPARE(service.asked, QStringList());
        // The day it has them, the next line is enough.
        ann.host->has = true;
        ann.host->setOnline(false);
        ann.host->setOnline(true);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
    }

    void anEveningGoesRound()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QVERIFY(!id.isEmpty());
        // At rest it is nobody's to open by accident.
        QVERIFY(!QFileInfo::exists(ann.worlds() + "/Skyhold"));
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);

        ann.cut();
        mia.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(mia.started->size(), 1, kWait);
        QCOMPARE(get(mia.played() + "/data/built.txt"), QByteArray("a hut\n"));
        mia.enter();
        // Nobody comes in before it is known which world it is.
        QVERIFY(!mia.keeper->openIn("pack").known);
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Open, kWait);
        QVERIFY(mia.keeper->openIn("pack").known);
        QCOMPARE(mia.keeper->openIn("pack").world, id);
        QVERIFY(mia.keeper->lets(id, kAnn));
        QVERIFY(!mia.keeper->lets(id, kTom));
        // The line is gone for a moment: whoever is in may stay, and it is known all along which world this is.
        mia.host->setOnline(false);
        QCOMPARE(mia.keeper->openIn("pack").world, id);
        QVERIFY(mia.keeper->lets(id, kAnn));
        mia.host->setOnline(true);
        QVERIFY(!mia.keeper->openIn("pack").known);
        QCOMPARE(mia.keeper->openIn("pack").world, id);
        QTRY_VERIFY_WITH_TIMEOUT(mia.keeper->openIn("pack").known, kWait);
        mia.build("a tower\n");
        mia.leave();
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].saves.size(), 2, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        QVERIFY(QDir(mia.worlds()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());

        // Ann comes on, and has it without doing anything.
        ann.start();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(ann.told("arrived"), kWait);
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        QCOMPARE(get(ann.played() + "/data/built.txt"), QByteArray("a hut\na tower\n"));
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Played, kWait);
    }

    void twoPressPlayTogether()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        ann.keeper->play(id);
        mia.keeper->play(id);
        QTRY_VERIFY_WITH_TIMEOUT(ann.started->size() + mia.started->size() == 1 && (ann.told("taken") || mia.told("taken") || ann.is(id) == Is::Played || mia.is(id) == Is::Played), kWait);
        QTest::qWait(500);
        QCOMPARE(ann.started->size() + mia.started->size(), 1);
        QCOMPARE(QDir(ann.worlds()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() + QDir(mia.worlds()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 1);
    }

    void anAnswerThatGotLost()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        QVERIFY(!id.isEmpty());
        // Taken out, and Portal never heard: it is given back, and then it can be played.
        service.lost = { "keep.take" };
        ann.keeper->play(id);
        QTRY_VERIFY_WITH_TIMEOUT(service.asked.contains("keep.leave"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(service.worlds[id].holder.isEmpty() && ann.is(id) == Is::Free, kWait);
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.enter();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Open, kWait);
        ann.build("a cellar\n");
        service.lost = { "keep.back" };
        ann.leave();
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].saves.size(), 2, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        QCOMPARE(service.worlds[id].saves.size(), 2);
    }

    void aStartThatCameToNothing()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.keeper->startFailed(id, "no Java");
        QTRY_VERIFY_WITH_TIMEOUT(service.worlds[id].holder.isEmpty() && ann.is(id) == Is::Free, kWait);
        QCOMPARE(service.worlds[id].saves.size(), 1);
        QVERIFY(QDir(ann.worlds()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    }

    void thePowerGoesWhileMiaPlays()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        mia.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(mia.started->size(), 1, kWait);
        mia.enter();
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Open, kWait);
        mia.build("a tower\n");
        mia.lock.reset();
        mia.cut();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Left, kWait);
        QCOMPARE(ann.card(id).card.who, QString("Mia"));
        QVERIFY(ann.card(id).card.without);

        // Mia is back: nothing goes out by itself.
        mia.start();
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Question, kWait);
        QTest::qWait(300);
        QCOMPARE(service.worlds[id].saves.size(), 1);
        mia.keeper->useEvening(id);
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].saves.size(), 2, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
    }

    void askedForBeforeItIsPutAway()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        // Ann's PC asks at once, and Mia's can't give it yet. As good as never asked: she gets it all the same.
        service.unheard = { "keep.want" };
        plays(service, mia, id, "a tower\n");
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        QCOMPARE(get(ann.played() + "/data/built.txt"), QByteArray("a hut\na tower\n"));
    }

    void theOthersWentOnWithout()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        mia.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(mia.started->size(), 1, kWait);
        mia.enter();
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Open, kWait);
        mia.build("a tower\n");
        mia.lock.reset();
        mia.cut();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Left, kWait);
        QString said = "waiting";
        ann.keeper->goOnWithout(id, [&](const QString& problem) { said = problem; });
        QTRY_COMPARE_WITH_TIMEOUT(said, QString(), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.enter();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Open, kWait);
        ann.build("a mill\n");
        ann.leave();
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].saves.size(), 2, kWait);

        // A week later. Mia's evening is still there, as a world of Mia's own, and the shared one is the others'.
        mia.start();
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Question, kWait);
        mia.keeper->useEvening(id);
        QTRY_VERIFY_WITH_TIMEOUT(mia.told("own"), kWait);
        QCOMPARE(worldsWith(mia, "a tower"), 1);
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        QCOMPARE(service.worlds[id].saves.size(), 2);
        mia.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(mia.started->size(), 1, kWait);
        QCOMPARE(get(mia.played() + "/data/built.txt"), QByteArray("a hut\na mill\n"));
        QCOMPARE(worldsWith(mia, "a tower"), 1);
    }

    void annPlaysWithoutInternet()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        ann.host->setOnline(false);
        QTRY_VERIFY_WITH_TIMEOUT(ann.card(id).card.is == Is::Offline && ann.card(id).card.alone, kWait);
        mia.host->setOnline(false);
        mia.keeper->playUnseen(id);
        ann.keeper->playUnseen(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        QCOMPARE(mia.started->size(), 0);  // only the owner can
        ann.enter();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Open, kWait);
        QVERIFY(!ann.keeper->openIn("pack").known);
        // The line is back, and nobody was faster: it is out to Ann from then on.
        ann.host->setOnline(true);
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].holder, kAnn, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->openIn("pack").known, kWait);
        ann.build("a bridge\n");
        ann.leave();
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].saves.size(), 2, kWait);

        // The same again, and this time Mia plays meanwhile.
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        mia.host->setOnline(true);
        // With the bridge. Before that she still sees the evening she knew.
        QTRY_VERIFY_WITH_TIMEOUT(mia.card(id).world.save && mia.card(id).world.save->number == 2 && mia.is(id) == Is::Free, kWait);
        ann.host->setOnline(false);
        ann.keeper->playUnseen(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 2, kWait);
        ann.enter();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Open, kWait);
        ann.build("a well\n");
        mia.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(mia.started->size(), 1, kWait);
        ann.host->setOnline(true);
        QTest::qWait(300);
        QCOMPARE(service.worlds[id].holder, kMia);
        QVERIFY(!ann.keeper->openIn("pack").known);
        ann.leave();
        QTRY_VERIFY_WITH_TIMEOUT(ann.told("own"), kWait);
        QCOMPARE(worldsWith(ann, "a well"), 1);
        QCOMPARE(service.worlds[id].saves.size(), 2);
        QCOMPARE(service.worlds[id].holder, kMia);
    }

    void theTurnForAnEveningWithoutInternetGetsLost()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.host->setOnline(false);
        ann.keeper->playUnseen(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.enter();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Open, kWait);
        ann.build("a bridge\n");
        // The service hears that it is Ann's, and she doesn't hear that it did.
        service.lost = { "keep.take" };
        ann.host->setOnline(true);
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].holder, kAnn, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->openIn("pack").known, kWait);
        ann.leave();
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].saves.size(), 2, kWait);
        QVERIFY(!ann.told("own"));
        QCOMPARE(worldsWith(ann, "a bridge"), 0);
    }

    void playIsPressedWhileTheLineIsNew()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.host->setOnline(false);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Offline, kWait);
        ann.host->setOnline(true);
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        QCOMPARE(service.worlds[id].holder, kAnn);
    }

    void aWorldThatIsOnlyVisitedKeepsNobodyWaiting()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, {});
        ann.keeper->let(id, kMia, false, {});
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Offered, kWait);
        // Offered or agreed to, nothing of it is on her PC.
        QTRY_VERIFY_WITH_TIMEOUT(mia.keeper->settled(), kWait);
        mia.keeper->agree(id, true, false, {});
        QTRY_VERIFY_WITH_TIMEOUT(mia.is(id) != Is::Offered && mia.keeper->settled(), kWait);
        // Ann played something else in the instance it lies in.
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->settled(), kWait);
        ann.quit();
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->settled(), kWait);
        // One that was played is waited for.
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.enter();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Open, kWait);
        ann.build("a pond\n");
        ann.quit();
        QVERIFY(!ann.keeper->settled());
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->settled(), kWait);
        QCOMPARE(service.worlds[id].saves.size(), 2);
    }

    void takenOffTheList()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        mia.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(mia.started->size(), 1, kWait);
        mia.enter();
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Open, kWait);
        mia.build("a tower\n");
        ann.keeper->unlet(id, kMia, {});
        QVERIFY(!ann.keeper->lets(id, kMia));
        QTRY_VERIFY_WITH_TIMEOUT(mia.told("gone"), kWait);
        QVERIFY(!mia.keeper->openIn("pack").known);
        mia.leave();
        QTRY_VERIFY_WITH_TIMEOUT(mia.told("own"), kWait);
        QCOMPARE(worldsWith(mia, "a tower"), 1);
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Over, kWait);
        mia.keeper->forget(id);
        QTRY_VERIFY_WITH_TIMEOUT(!mia.keeper->world(id), kWait);
        QVERIFY(!QFileInfo::exists(mia.dir.path() + "/pack/shared-worlds"));
        QCOMPARE(worldsWith(mia, "a tower"), 1);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
    }

    void anOfferIsTakenBack()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, {});
        ann.keeper->let(id, kMia, true, {});
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Offered, kWait);
        const QString name = mia.card(id).world.name;
        QVERIFY(!name.isEmpty());
        // What was asked about it goes first, and the last thing said about it still has its name.
        QStringList order;
        connect(mia.keeper.get(), &Keeper::dropped, this, [&order](const QString& world) { order.append("dropped " + world); });
        connect(mia.keeper.get(), &Keeper::news, this, [&order](const QString& kind, const QString&, const QString& detail) { order.append(kind + " " + detail); });
        ann.keeper->unlet(id, kMia, {});
        QTRY_COMPARE_WITH_TIMEOUT(order, QStringList({ "dropped " + id, "gone " + name }), kWait);
        QVERIFY(!mia.keeper->world(id));
        disconnect(mia.keeper.get(), nullptr, this, nullptr);
    }

    // It ended while an earlier state was on its way to become the newest: nobody played in that one.
    void takenOffWhileGoingBack()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        plays(service, ann, id, "a mistake\n");
        QVERIFY(!QTest::currentTestFailed());
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        service.unheard = { "keep.back" };
        ann.keeper->goBack(id, QByteArray::fromHex(service.worlds[id].saves.first().mark.toLatin1()));
        QTRY_VERIFY_WITH_TIMEOUT(ann.card(id).here.waiting, kWait);
        const int before = worldsWith(ann, "a hut");
        service.worlds.clear();
        ann.host->setOnline(false);
        ann.host->setOnline(true);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Over, kWait);
        ann.keeper->forget(id);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->world(id), kWait);
        QVERIFY(!ann.told("own"));
        QCOMPARE(worldsWith(ann, "a hut"), before);
    }

    void anotherWorldIsOpenWhileOneIsTaken()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.lock = std::make_unique<WorldSpace::WorldHold>(ann.ordinary());
        QVERIFY(ann.lock->held());
        ann.host->running = true;
        ann.keeper->worldEntered("pack");
        QVERIFY(!ann.keeper->openIn("pack").known);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->openIn("pack").known, kWait);
        QCOMPARE(ann.keeper->openIn("pack").world, QString());
        // Nobody opened the other one: it goes back.
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        QCOMPARE(service.worlds[id].saves.size(), 1);
    }

    void whichWorldIsOpenCantBeSeen()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.ordinary();
        QSignalSpy cannotTell(ann.keeper.get(), &Keeper::cannotTell);
        ann.host->running = true;
        ann.keeper->worldEntered("pack");
        QTRY_COMPARE_WITH_TIMEOUT(cannotTell.size(), 1, kWait);
        QVERIFY(!ann.keeper->openIn("pack").known);
        QTest::qWait(3000);
        QVERIFY(!ann.keeper->openIn("pack").known);
        // Later it can, without anybody doing anything.
        QFile file(ann.played() + "/session.lock");
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        ann.lock = std::make_unique<WorldSpace::WorldHold>(ann.played());
        QVERIFY(ann.lock->held());
        QTRY_COMPARE_WITH_TIMEOUT(ann.keeper->openIn("pack").world, id, kWait);
        QVERIFY(ann.keeper->openIn("pack").known);
        QCOMPARE(cannotTell.size(), 1);
    }

    void anOldGameTakesItsTime()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.host->minecraft = "1.12.2";
        ann.host->running = true;
        const auto lockAt = [](const QString& world, const QDateTime& when) {
            QFile file(world + "/session.lock");
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.setFileTime(when, QFileDevice::FileModificationTime));
        };
        const QDateTime now = QDateTime::currentDateTime();
        // The other one was open yesterday. This one began to open five minutes before the player was in it.
        const QString other = ann.ordinary();
        lockAt(other, now.addDays(-1));
        lockAt(ann.played(), now.addSecs(-300));
        ann.keeper->worldEntered("pack");
        QTRY_COMPARE_WITH_TIMEOUT(ann.keeper->openIn("pack").world, id, kWait);
        QVERIFY(ann.keeper->openIn("pack").known);
        ann.keeper->worldLeft("pack");
        // And now the other.
        lockAt(other, now.addSecs(30));
        ann.keeper->worldEntered("pack");
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->openIn("pack").known, kWait);
        QCOMPARE(ann.keeper->openIn("pack").world, QString());
    }

    // Two people on one PC: what the first of them left in the game is not the second one's to open to friends.
    void anotherAccountsEveningIsStillThere()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        const QString world = ann.played();
        const QString other = ann.ordinary();
        ann.cut();
        ann.account = kTom;
        ann.data = "other";
        QVERIFY(QDir().mkpath(ann.dir.path() + "/other"));
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->openIn("pack").known, kWait);
        put(world + "/session.lock", "x");
        ann.lock = std::make_unique<WorldSpace::WorldHold>(world);
        QVERIFY(ann.lock->held());
        QSignalSpy cannotTell(ann.keeper.get(), &Keeper::cannotTell);
        ann.keeper->worldEntered("pack");
        QTRY_COMPARE_WITH_TIMEOUT(cannotTell.size(), 1, kWait);
        QVERIFY(!ann.keeper->openIn("pack").known);
        ann.keeper->worldLeft("pack");
        // Their own world is theirs to open.
        ann.lock = std::make_unique<WorldSpace::WorldHold>(other);
        QVERIFY(ann.lock->held());
        ann.keeper->worldEntered("pack");
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->openIn("pack").known, kWait);
        QCOMPARE(ann.keeper->openIn("pack").world, QString());
    }

    void anotherWorldIsOpenAndTheSharedOneIsGone()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        QVERIFY(QDir(ann.played()).removeRecursively());
        // The same land: it may be the shared one under another name.
        const QString other = ann.ordinary();
        put(other + "/level.dat", level());
        ann.lock = std::make_unique<WorldSpace::WorldHold>(other);
        QVERIFY(ann.lock->held());
        ann.host->running = true;
        ann.keeper->worldEntered("pack");
        QTest::qWait(3000);
        QVERIFY(!ann.keeper->openIn("pack").known);
        ann.keeper->worldLeft("pack");
        put(other + "/level.dat", level(8));
        ann.keeper->worldEntered("pack");
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->openIn("pack").known, kWait);
        QCOMPARE(ann.keeper->openIn("pack").world, QString());
    }

    void aWorldWithoutACardStaysClosed()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        const QString world = ann.played();
        ann.cut();
        // What Portal keeps about it can't be read, and the service doesn't say it either.
        put(ann.dir.path() + "/data/" + id + ".place", "{");
        service.worlds.clear();
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->openIn("pack").known, kWait);
        put(world + "/session.lock", "x");
        ann.lock = std::make_unique<WorldSpace::WorldHold>(world);
        QVERIFY(ann.lock->held());
        ann.keeper->worldEntered("pack");
        QTest::qWait(3000);
        QVERIFY(!ann.keeper->openIn("pack").known);
    }

    void aNoteThatCantBeReadIsNotWrittenOver()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        QVERIFY(!id.isEmpty());
        ann.cut();
        const QString note = ann.dir.path() + "/data/" + id + ".place";
        const QByteArray written = get(note);
        QVERIFY(!written.isEmpty());
        Held held(note);
        if (!held.works())
            QSKIP("Files cannot be locked here");
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        QTest::qWait(500);
        QVERIFY(!ann.keeper->world(id));
        // Whoever asks can tell it from one that is gone.
        QVERIFY(ann.keeper->unread(id));
        QCOMPARE(ann.keeper->unreadIn("pack").value(0), QStringList{ "Skyhold" });
        QVERIFY(ann.keeper->unreadIn("other").isEmpty());
        held.release();
        QCOMPARE(get(note), written);
        // It is looked at again, and the world is where it was.
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        QCOMPARE(ann.card(id).instanceId, QString("pack"));
        QVERIFY(!ann.keeper->unread(id) && ann.keeper->unreadIn("pack").isEmpty());

        // One that makes no sense any more is kept beside the new one.
        ann.cut();
        put(note, "{");
        ann.start();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::NoPlace, kWait);
        QCOMPARE(get(note + ".bad"), QByteArray("{"));
    }

    void deletedInTheGamesOwnList()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.enter();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Open, kWait);
        ann.build("a tower\n");
        ann.lock.reset();
        QVERIFY(QDir(ann.played()).removeRecursively());
        ann.keeper->worldLeft("pack");
        ann.quit();
        QTRY_VERIFY_WITH_TIMEOUT(ann.card(id).here.gone, kWait);
        QCOMPARE(ann.is(id), Is::Unclear);
        QTRY_VERIFY_WITH_TIMEOUT((ann.keeper->letGo(id), ann.is(id) == Is::Free), kWait);
        QCOMPARE(service.worlds[id].saves.size(), 1);
        QCOMPARE(service.worlds[id].holder, QString());
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 2, kWait);
        QCOMPARE(get(ann.played() + "/data/built.txt"), QByteArray("a hut\n"));
    }

    void theInstanceHasAnotherName()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.host->name = "pack (2)";
        ann.enter();
        QVERIFY(!ann.keeper->openIn("pack (2)").known);
        QTRY_COMPARE_WITH_TIMEOUT(ann.keeper->openIn("pack (2)").world, id, kWait);
        QVERIFY(ann.keeper->openIn("pack (2)").known);
        ann.quit();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
    }

    void theOwnerEndsItAndHasTheWorldBack()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->end(id, {});
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->world(id), kWait);
        QCOMPARE(get(ann.worlds() + "/Skyhold/data/built.txt"), QByteArray("a hut\n"));
        QVERIFY(!QFileInfo::exists(ann.dir.path() + "/pack/shared-worlds"));
    }

    void calledOffBeforeItIsShared()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        makeWorld(ann.worlds() + "/Skyhold");
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        QString said = "nothing";
        const auto hear = [&said](const QString& problem) { said = problem; };
        const QString one = ann.keeper->share("pack", "Skyhold", "Skyhold", hear);
        QVERIFY(!one.isEmpty());
        // One folder is shared once.
        QString other;
        QCOMPARE(ann.keeper->share("pack", "skyhold", "Skyhold", [&other](const QString& problem) { other = problem; }), QString());
        QVERIFY(!other.isEmpty());
        ann.keeper->unshare(one);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->world(one), kWait);
        QVERIFY(!service.asked.contains("keep.start"));
        QCOMPARE(said, QString("nothing"));
        QCOMPARE(get(ann.worlds() + "/Skyhold/data/built.txt"), QByteArray("a hut\n"));
        QVERIFY(!QFileInfo::exists(ann.dir.path() + "/pack/shared-worlds"));

        // The service has it already, and Portal didn't hear so.
        service.lost = { "keep.start" };
        const QString two = ann.keeper->share("pack", "Skyhold", "Skyhold", hear);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.card(two).problem.isEmpty(), kWait);
        QCOMPARE(service.worlds.size(), size_t(1));
        ann.keeper->unshare(two);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->world(two), kWait);
        QVERIFY(service.worlds.empty());
        QCOMPARE(said, QString("nothing"));
        QCOMPARE(worldsWith(ann, "a hut"), 1);
        QVERIFY(!QFileInfo::exists(ann.dir.path() + "/pack/shared-worlds"));
    }

    void calledOffWhileItIsPutAway()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString world = ann.worlds() + "/Skyhold";
        makeWorld(world);
        const QByteArray before = get(world + "/level.dat");
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        QString said = "nothing";
        QString id;
        bool off = false;
        // The service has it, and at this moment its folder is on the way to its copy.
        const auto watch = connect(ann.keeper.get(), &Keeper::changed, this, [&] {
            const Keeper::Shown now = ann.card(id);
            if (off || !now.sharing || !now.world.save)
                return;
            off = true;
            ann.keeper->unshare(id);
        });
        id = ann.keeper->share("pack", "Skyhold", "Our hill", [&said](const QString& problem) { said = problem; });
        QTRY_VERIFY_WITH_TIMEOUT(off, kWait);
        disconnect(watch);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->world(id), kWait);
        QVERIFY(service.worlds.empty());
        QCOMPARE(said, QString("nothing"));
        QCOMPARE(get(world + "/level.dat"), before);
        QCOMPARE(worldsWith(ann, "a hut"), 1);
        QVERIFY(!QFileInfo::exists(ann.dir.path() + "/pack/shared-worlds"));
    }

    // What was put away already is in the instance, and that isn't there for a while.
    void calledOffWhileItsInstanceIsAway()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString world = ann.worlds() + "/Skyhold";
        const QString pack = ann.dir.path() + "/pack";
        makeWorld(world);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        // Portal tries that again after a few seconds.
        service.lost = { "keep.end" };
        QString id;
        bool off = false;
        const auto watch = connect(ann.keeper.get(), &Keeper::changed, this, [&] {
            const Keeper::Shown now = ann.card(id);
            if (off || !now.sharing || !now.world.save)
                return;
            off = true;
            ann.keeper->unshare(id);
        });
        id = ann.keeper->share("pack", "Skyhold", "Skyhold", {});
        QTRY_VERIFY_WITH_TIMEOUT(service.asked.contains("keep.end"), kWait);
        disconnect(watch);
        QVERIFY(QDir().rename(pack, pack + "-away"));
        QTRY_VERIFY_WITH_TIMEOUT(!ann.card(id).problem.isEmpty(), kWait);
        QCOMPARE(ann.is(id), Is::Over);
        QVERIFY(ann.card(id).unsure);
        QVERIFY(QFileInfo::exists(ann.dir.path() + "/data/" + id + ".json"));
        QVERIFY(QDir().rename(pack + "-away", pack));
        ann.keeper->keepAsOwn(id);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->world(id), kWait);
        QCOMPARE(get(world + "/data/built.txt"), QByteArray("a hut\n"));
        QCOMPARE(worldsWith(ann, "a hut"), 1);
    }

    void whatIsOverStaysWhileItsInstanceIsAway()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        ann.keeper->end(id, {});
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Over, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(mia.keeper->settled(), kWait);
        const QString pack = mia.dir.path() + "/pack";
        QVERIFY(QDir().rename(pack, pack + "-away"));
        mia.keeper->again(id);
        QTRY_VERIFY_WITH_TIMEOUT(mia.card(id).here.place == WorldHere::Place::Gone, kWait);
        QVERIFY(mia.card(id).unsure);
        mia.keeper->keepAsOwn(id);
        QTRY_VERIFY_WITH_TIMEOUT(!mia.card(id).problem.isEmpty(), kWait);
        QVERIFY(QFileInfo::exists(mia.dir.path() + "/data/" + id + ".place"));
        QVERIFY(QDir().rename(pack + "-away", pack));
        mia.keeper->again(id);
        QTRY_VERIFY_WITH_TIMEOUT(mia.card(id).here.place == WorldHere::Place::There, kWait);
        mia.keeper->keepAsOwn(id);
        QTRY_VERIFY_WITH_TIMEOUT(!mia.keeper->world(id), kWait);
        QCOMPARE(worldsWith(mia, "a hut"), 1);
    }

    void aDamagedCopyGoesOnlyWhenThePlayerSaysSo()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString world = ann.worlds() + "/Skyhold";
        makeWorld(world);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        service.unheard = { "keep.start" };
        const QString id = ann.keeper->share("pack", "Skyhold", "Skyhold", {});
        QTRY_VERIFY_WITH_TIMEOUT(!ann.card(id).problem.isEmpty(), kWait);
        // The world is gone, and the only copy of it can't be read.
        const QString saves = ann.dir.path() + "/pack/shared-worlds/" + id + "/saves";
        const QStringList copies = QDir(saves).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QCOMPARE(copies.size(), 1);
        const QString list = saves + "/" + copies.first() + "/list";
        put(list, "x");
        QVERIFY(QDir(world).removeRecursively());
        service.unheard.clear();
        ann.keeper->again(id);
        QTRY_VERIFY_WITH_TIMEOUT(ann.is(id) == Is::Over && !ann.card(id).problem.isEmpty(), kWait);
        QVERIFY(ann.card(id).unsure);
        ann.keeper->keepAsOwn(id);
        QTest::qWait(500);
        QCOMPARE(get(list), QByteArray("x"));
        QVERIFY(ann.keeper->world(id));
        ann.keeper->forget(id);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->world(id), kWait);
        QVERIFY(!QFileInfo::exists(ann.dir.path() + "/pack/shared-worlds"));
    }

    void anotherWorldGetsTheNameMeanwhile()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString world = ann.worlds() + "/Skyhold";
        makeWorld(world);
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        service.unheard = { "keep.start" };
        QString said = "nothing";
        const QString id = ann.keeper->share("pack", "Skyhold", "Skyhold", [&said](const QString& problem) { said = problem; });
        QTRY_VERIFY_WITH_TIMEOUT(!ann.card(id).problem.isEmpty(), kWait);
        QVERIFY(QDir(world).removeRecursively());
        put(world + "/level.dat", level(8));
        put(world + "/data/built.txt", "a cave\n");
        service.unheard.clear();
        ann.keeper->again(id);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->world(id), kWait);
        QVERIFY(said != "nothing" && !said.isEmpty());
        QVERIFY(service.worlds.empty());
        // The new one is untouched, and the last copy of the old one isn't gone either.
        QCOMPARE(get(world + "/data/built.txt"), QByteArray("a cave\n"));
        QCOMPARE(worldsWith(ann, "a hut"), 1);
    }

    void whoWasChosenIsAskedAfterARestart()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        makeWorld(ann.worlds() + "/Skyhold");
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        service.unheard = { "keep.start" };
        const QString id = ann.keeper->share("pack", "Skyhold", "Skyhold", {}, { { kMia, true }, { kTom, false } });
        QTRY_VERIFY_WITH_TIMEOUT(!ann.card(id).problem.isEmpty(), kWait);
        ann.cut();
        QVERIFY(service.worlds.empty());
        service.unheard.clear();
        // One of the two answers doesn't arrive, so that one is asked again.
        service.lost = { "keep.let" };
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(ann.told("shared"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].people.size(), 2, kWait);
        QVERIFY(service.worlds[id].people[kMia].first);
        QVERIFY(!service.worlds[id].people[kTom].first);
        QTRY_COMPARE_WITH_TIMEOUT(service.asked.count("keep.let"), 3, kWait);
        // Somebody who is taken out again stays out.
        ann.keeper->unlet(id, kTom, {});
        QTest::qWait(500);
        ann.cut();
        ann.start();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        QCOMPARE(service.asked.count("keep.let"), 3);
        QVERIFY(!service.worlds[id].people.contains(kTom));
    }

    void backToBefore()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        const QString id = shared(service, ann, {});
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        ann.enter();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Open, kWait);
        ann.build("a mistake\n");
        ann.leave();
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        QCOMPARE(service.worlds[id].saves.size(), 2);
        ann.keeper->goBack(id, QByteArray::fromHex(service.worlds[id].saves.first().mark.toLatin1()));
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds[id].saves.size(), 3, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 2, kWait);
        QCOMPARE(get(ann.played() + "/data/built.txt"), QByteArray("a hut\n"));
    }

    void playedOnWhileEverybodyIsAway()
    {
        FakeService service;
        FakeGoogle google;
        Pc ann(&service, kAnn, &google, true);
        Pc mia(&service, kMia, &google, true);
        const QString id = shared(service, ann, { &mia });
        QVERIFY(!id.isEmpty());
        // Mia's PC gets the key from Ann's, with the world or after it.
        QTRY_VERIFY_WITH_TIMEOUT(!service.worlds[id].print.isEmpty(), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(mia.dir.path() + "/data/" + id + ".key"), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!service.worlds[id].places.isEmpty(), kWait);
        mia.cut();
        plays(service, ann, id, "a bridge\n");
        QVERIFY(!QTest::currentTestFailed());
        const QString mark = service.worlds[id].saves.constLast().mark;
        QTRY_VERIFY_WITH_TIMEOUT(std::any_of(service.worlds[id].places.cbegin(), service.worlds[id].places.cend(), [&](const auto& one) { return std::get<1>(one) == mark; }), kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!ann.keeper->working(), kWait);
        ann.cut();
        // Nobody else is there, and she has all of it.
        mia.start();
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        mia.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(mia.started->size(), 1, kWait);
        QCOMPARE(get(mia.played() + "/data/built.txt"), QByteArray("a hut\na bridge\n"));
    }

    void whatLiesThereIsNotPassedOver()
    {
        FakeService service;
        FakeGoogle google;
        Pc ann(&service, kAnn, &google, true);
        Pc mia(&service, kMia, &google, true);
        const QString id = shared(service, ann, { &mia });
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(mia.dir.path() + "/data/" + id + ".key"), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        ann.cut();
        plays(service, mia, id, "a mill\n");
        QVERIFY(!QTest::currentTestFailed());
        const QString mark = service.worlds[id].saves.constLast().mark;
        QTRY_VERIFY_WITH_TIMEOUT(std::any_of(service.worlds[id].places.cbegin(), service.worlds[id].places.cend(), [&](const auto& one) { return std::get<1>(one) == mark; }), kWait);
        mia.cut();
        // Google doesn't answer. Not even the owner goes on without Mia's evening for that.
        google.down = true;
        ann.start();
        QTRY_VERIFY_WITH_TIMEOUT(!ann.card(id).problem.isEmpty(), kWait);
        QCOMPARE(ann.is(id), Is::Getting);
        QVERIFY(!ann.card(id).card.without);
        QString said = "waiting";
        ann.keeper->goOnWithout(id, [&](const QString& problem) { said = problem; });
        QTRY_COMPARE_WITH_TIMEOUT(said, QStringLiteral("placed"), kWait);
        // It answers, and there is nothing any more: now it is up to her.
        google.down = false;
        google.files.clear();
        ann.keeper->again(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Missing, kWait);
        QVERIFY(ann.card(id).card.without);
        ann.keeper->goOnWithout(id, [&](const QString& problem) { said = problem; });
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        QCOMPARE(service.worlds[id].saves.size(), 1);
        QCOMPARE(ann.card(id).world.aside.size(), 1);
        QCOMPARE(ann.card(id).world.aside.constFirst().saves, 1);
        // Mia's evening is a world of her own by the time she looks, and Ann can still have it back.
        mia.start();
        QTRY_COMPARE_WITH_TIMEOUT(worldsWith(mia, "a mill"), 1, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        said = "waiting";
        ann.keeper->bringBack(id, ann.card(id).world.aside.constFirst().batch, [&](const QString& problem) { said = problem; });
        QTRY_COMPARE_WITH_TIMEOUT(said, QString(), kWait);
        QCOMPARE(service.worlds[id].saves.constLast().mark, mark);
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        ann.keeper->play(id);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
        QCOMPARE(get(ann.played() + "/data/built.txt"), QByteArray("a hut\na mill\n"));
        QCOMPARE(worldsWith(mia, "a mill"), 1);
    }

    void carryingItOnTakesADrive()
    {
        FakeService service;
        FakeGoogle google;
        // Nobody has one yet. Ann owns it, so she can always play.
        Pc ann(&service, kAnn, &google, false);
        Pc mia(&service, kMia, &google, false);
        makeWorld(ann.worlds() + "/Skyhold");
        QTRY_VERIFY_WITH_TIMEOUT(ann.keeper->available(), kWait);
        ann.keeper->share("pack", "Skyhold", "Skyhold", {});
        QTRY_COMPARE_WITH_TIMEOUT(service.worlds.size(), size_t(1), kWait);
        const QString id = service.worlds.begin()->first;
        QTRY_COMPARE_WITH_TIMEOUT(ann.is(id), Is::Free, kWait);
        ann.keeper->let(id, kMia, true, {});
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Offered, kWait);
        mia.keeper->agree(id, true, true, {});
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::NoDrive, kWait);
        QDir().mkpath(mia.worlds());
        mia.keeper->setPlace(id, "pack", [](const QString& said) { QCOMPARE(said, QString()); });
        QTest::qWait(1000);
        mia.keeper->play(id);
        QTRY_VERIFY_WITH_TIMEOUT(mia.told("connect"), kWait);
        QCOMPARE(mia.started->size(), 0);
        QVERIFY(service.worlds[id].holder.isEmpty());
    }

    void otherModsDoNotOpenIt()
    {
        FakeService service;
        Pc ann(&service, kAnn);
        Pc mia(&service, kMia);
        const QString id = shared(service, ann, { &mia });
        QTRY_COMPARE_WITH_TIMEOUT(mia.is(id), Is::Free, kWait);
        QSignalSpy differs(mia.keeper.get(), &Keeper::differs);
        mia.host->rules = "others";
        mia.keeper->play(id, true);  // only its owner can say that it doesn't matter
        QTRY_COMPARE_WITH_TIMEOUT(differs.size(), 1, kWait);
        QVERIFY(differs.first().at(2).toBool());
        QCOMPARE(mia.started->size(), 0);
        QVERIFY(service.worlds[id].holder.isEmpty());
        ann.host->rules = "others";
        ann.keeper->play(id, true);
        QTRY_COMPARE_WITH_TIMEOUT(ann.started->size(), 1, kWait);
    }
};

QTEST_GUILESS_MAIN(KeeperTest)

#include "Keeper_test.moc"
