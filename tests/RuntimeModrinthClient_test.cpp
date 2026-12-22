// SPDX-License-Identifier: GPL-3.0-only
#include "RuntimeTestSupport.h"

#include <QElapsedTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <utility>

#include "minecraft/runtime/ModrinthClient.h"

using namespace Runtime;

namespace {

/** An answer that never touches a socket. */
class CannedReply : public QNetworkReply {
   public:
    CannedReply(const QNetworkRequest& request,
                int status,
                const QByteArray& body,
                const QByteArray& resetHeader,
                bool connectionFails,
                QObject* parent,
                int delayMs = 0)
        : QNetworkReply(parent), m_body(body)
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::GetOperation);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        if (status != 0)
            setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        if (!resetHeader.isEmpty())
            setRawHeader("X-Ratelimit-Reset", resetHeader);
        if (connectionFails)
            setError(QNetworkReply::ConnectionRefusedError, QStringLiteral("connection refused (test)"));
        else if (status >= 400)
            setError(QNetworkReply::UnknownContentError, QStringLiteral("HTTP %1 (test)").arg(status));
        QTimer::singleShot(delayMs, this, [this] {
            setFinished(true);
            emit readyRead();
            emit finished();
        });
    }

    void abort() override {}
    qint64 bytesAvailable() const override { return m_body.size() - m_position + QIODevice::bytesAvailable(); }

   protected:
    qint64 readData(char* data, qint64 maxSize) override
    {
        const qint64 count = qMin<qint64>(maxSize, m_body.size() - m_position);
        if (count <= 0)
            return -1;
        memcpy(data, m_body.constData() + m_position, static_cast<size_t>(count));
        m_position += count;
        return count;
    }

   private:
    QByteArray m_body;
    qint64 m_position = 0;
};

struct Canned {
    int status = 200;
    QByteArray body;
    QByteArray resetHeader;
    bool connectionFails = false;
};

class FakeNetwork : public QNetworkAccessManager {
   public:
    QList<Canned> script;
    QList<QNetworkRequest> seen;

   protected:
    QNetworkReply* createRequest(Operation, const QNetworkRequest& request, QIODevice*) override
    {
        const qsizetype index = qMin<qsizetype>(seen.size(), script.size() - 1);
        seen.append(request);
        const Canned canned = script.isEmpty() ? Canned{ 404, {}, {}, false } : script.at(index);
        return new CannedReply(request, canned.status, canned.body, canned.resetHeader, canned.connectionFails, this);
    }
};

/** A content network that has some files and answers pieces of them, each file after its own pause. */
class FakeCdn : public QNetworkAccessManager {
   public:
    QHash<QString, QByteArray> files;
    QHash<QString, int> pauseMs;
    QList<QNetworkRequest> seen;
    int open = 0;
    int mostOpen = 0;

   protected:
    QNetworkReply* createRequest(Operation, const QNetworkRequest& request, QIODevice*) override
    {
        seen.append(request);
        const QString url = request.url().toString();
        static const QRegularExpression s_range(QStringLiteral("^bytes=(\\d+)-(\\d+)$"));
        const QRegularExpressionMatch range = s_range.match(QString::fromLatin1(request.rawHeader("Range")));
        CannedReply* reply = nullptr;
        if (!files.contains(url)) {
            reply = new CannedReply(request, 404, {}, {}, false, this, pauseMs.value(url));
        } else if (!range.hasMatch()) {
            reply = new CannedReply(request, 200, files.value(url), {}, false, this, pauseMs.value(url));
        } else {
            const qint64 from = range.captured(1).toLongLong();
            const qint64 to = range.captured(2).toLongLong();
            reply = new CannedReply(request, 206, files.value(url).mid(from, to - from + 1), {}, false, this, pauseMs.value(url));
        }
        mostOpen = std::max(mostOpen, ++open);
        connect(reply, &QNetworkReply::finished, this, [this] { --open; });
        return reply;
    }
};

void put16(QByteArray& out, quint16 value)
{
    out.append(static_cast<char>(value & 0xff)).append(static_cast<char>(value >> 8));
}
void put32(QByteArray& out, quint32 value)
{
    put16(out, static_cast<quint16>(value & 0xffff));
    put16(out, static_cast<quint16>(value >> 16));
}

/** A jar with its files stored as they are, in this order. */
QByteArray storedZip(const QList<std::pair<QByteArray, QByteArray>>& files)
{
    QByteArray body;
    QByteArray index;
    for (const auto& [name, data] : files) {
        const auto at = static_cast<quint32>(body.size());
        put32(body, 0x04034b50);
        for (const quint16 value : { quint16(20), quint16(0), quint16(0), quint16(0), quint16(0) })
            put16(body, value);
        put32(body, 0);
        put32(body, static_cast<quint32>(data.size()));
        put32(body, static_cast<quint32>(data.size()));
        put16(body, static_cast<quint16>(name.size()));
        put16(body, 0);
        body += name + data;

        put32(index, 0x02014b50);
        for (const quint16 value : { quint16(20), quint16(20), quint16(0), quint16(0), quint16(0), quint16(0) })
            put16(index, value);
        put32(index, 0);
        put32(index, static_cast<quint32>(data.size()));
        put32(index, static_cast<quint32>(data.size()));
        put16(index, static_cast<quint16>(name.size()));
        for (int i = 0; i < 4; ++i)
            put16(index, 0);
        put32(index, 0);
        put32(index, at);
        index += name;
    }
    QByteArray out = body + index;
    put32(out, 0x06054b50);
    put16(out, 0);
    put16(out, 0);
    put16(out, static_cast<quint16>(files.size()));
    put16(out, static_cast<quint16>(files.size()));
    put32(out, static_cast<quint32>(index.size()));
    put32(out, static_cast<quint32>(body.size()));
    put16(out, 0);
    return out;
}

QByteArray fabricNeeding(const QByteArray& range)
{
    return R"({"depends":{"fabricloader":")" + range + R"("}})";
}

ModrinthClient::Config quick()
{
    ModrinthClient::Config config;
    config.minIntervalMs = 0;
    config.retryBackoffMs = 1;
    config.maxRateLimitWaitMs = 5;
    return config;
}

QByteArray fixture(const QString& name)
{
    return Testing::readFile(Testing::dataPath(QStringLiteral("modrinth/") + name));
}

}  // namespace

class ModrinthClientTest : public QObject {
    Q_OBJECT

   private slots:
    void urlsAreBuiltTheWayTheApiWantsThem()
    {
        ModrinthClient client(quick());
        QCOMPARE(client.projectUrl(QStringLiteral("sodium")).toString(), QStringLiteral("https://api.modrinth.com/v2/project/sodium"));
        const QUrl url =
            client.versionsUrl(QStringLiteral("sodium"), { QStringLiteral("fabric"), QStringLiteral("quilt") }, QStringLiteral("1.21.1"));
        QCOMPARE(QString::fromLatin1(url.toEncoded()),
                 QStringLiteral("https://api.modrinth.com/v2/project/sodium/"
                                "version?loaders=%5B%22fabric%22%2C%22quilt%22%5D&game_versions=%5B%221.21.1%22%5D"));
        // the array arrives as the JSON the API expects
        const QUrlQuery query(url);
        QCOMPARE(query.queryItemValue(QStringLiteral("loaders"), QUrl::FullyDecoded), QStringLiteral("[\"fabric\",\"quilt\"]"));
        QCOMPARE(query.queryItemValue(QStringLiteral("game_versions"), QUrl::FullyDecoded), QStringLiteral("[\"1.21.1\"]"));
    }

    void oddCharactersInASlugCannotChangeThePath()
    {
        ModrinthClient client(quick());
        const QString url = QString::fromLatin1(client.projectUrl(QStringLiteral("a/b?c#d e")).toEncoded());
        QCOMPARE(url, QStringLiteral("https://api.modrinth.com/v2/project/a%2Fb%3Fc%23d%20e"));
    }

    void aBaseUrlCanBeChanged()
    {
        ModrinthClient::Config config = quick();
        config.baseUrl = QStringLiteral("http://localhost:9/v2");
        ModrinthClient client(config);
        QCOMPARE(client.projectUrl(QStringLiteral("x")).toString(), QStringLiteral("http://localhost:9/v2/project/x"));
    }

    void everyRequestSaysWhoIsAsking()
    {
        FakeNetwork network;
        network.script = { { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient client(quick(), &network);
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), qsizetype(1));
        QCOMPARE(network.seen.first().header(QNetworkRequest::UserAgentHeader).toString(),
                 QStringLiteral("PortalLauncher/dev (github.com/Portal-Launcher/PortalLauncher)"));
        QCOMPARE(network.seen.first().rawHeader("Accept"), QByteArray("application/json"));
        QCOMPARE(network.seen.first().transferTimeout(), 20000);

        ModrinthClient::Config config = quick();
        config.userAgent = QStringLiteral("Portal/9 (test)");
        FakeNetwork other;
        other.script = network.script;
        ModrinthClient custom(config, &other);
        custom.project(QStringLiteral("sodium"));
        QCOMPARE(other.seen.first().header(QNetworkRequest::UserAgentHeader).toString(), QStringLiteral("Portal/9 (test)"));
    }

    void onlyGetRequestsAreEverMade()
    {
        // two public GETs and nothing that could change anything on the other side
        FakeNetwork network;
        network.script = { { 200, QByteArrayLiteral("[]"), {}, false } };
        ModrinthClient client(quick(), &network);
        client.versions(QStringLiteral("x"), { QStringLiteral("fabric") }, QStringLiteral("1.21.1"));
        QCOMPARE(network.seen.size(), qsizetype(1));
        QVERIFY(!network.seen.first().hasRawHeader("Authorization"));
        QVERIFY(!network.seen.first().hasRawHeader("Cookie"));
    }

    void aProjectAnswerIsParsed()
    {
        FakeNetwork network;
        network.script = { { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient client(quick(), &network);
        const Lookup<ModrinthProject> result = client.project(QStringLiteral("sodium"));
        QVERIFY(result.ok());
        QCOMPARE(result.value.slug, QStringLiteral("sodium"));
        QCOMPARE(result.value.id, QStringLiteral("AANobbMI"));
        QCOMPARE(result.value.projectType, QStringLiteral("mod"));
        QCOMPARE(result.value.clientSide, QStringLiteral("required"));
        QCOMPARE(result.value.license, QStringLiteral("LicenseRef-Polyform-Shield-1.0.0"));
        QVERIFY(result.value.loaders.contains(QStringLiteral("fabric")));
        QVERIFY(result.value.gameVersions.contains(QStringLiteral("1.21.1")));
    }

    void versionAnswersAreParsedWithFilesHashesAndDependencies()
    {
        FakeNetwork network;
        network.script = { { 200, fixture(QStringLiteral("version/iris@fabric@1.21.1.json")), {}, false } };
        ModrinthClient client(quick(), &network);
        const Lookup<QList<ModrinthVersion>> result =
            client.versions(QStringLiteral("iris"), { QStringLiteral("fabric") }, QStringLiteral("1.21.1"));
        QVERIFY(result.ok());
        QVERIFY(!result.value.isEmpty());
        const ModrinthVersion& first = result.value.first();
        QVERIFY(!first.id.isEmpty());
        QVERIFY(first.published.isValid());
        QVERIFY(first.loaders.contains(QStringLiteral("fabric")));
        QVERIFY(first.gameVersions.contains(QStringLiteral("1.21.1")));
        QVERIFY(first.primaryFile() != nullptr);
        QCOMPARE(first.primaryFile()->sha1.size(), qsizetype(40));
        QCOMPARE(first.primaryFile()->sha512.size(), qsizetype(128));
        QVERIFY(first.primaryFile()->url.startsWith(QLatin1String("https://cdn.modrinth.com/")));
        QVERIFY(first.primaryFile()->size > 0);
        bool needsSodium = false;
        for (const ModrinthDependency& dependency : first.dependencies)
            needsSodium = needsSodium || (dependency.type == ModrinthDependency::Type::Required && !dependency.projectId.isEmpty());
        QVERIFY(needsSodium);
    }

    void aMissingProjectIsNotAFailure()
    {
        FakeNetwork network;
        network.script = { { 404, QByteArrayLiteral("{\"error\":\"not_found\"}"), {}, false } };
        ModrinthClient client(quick(), &network);
        QCOMPARE(client.project(QStringLiteral("nope")).status, Lookup<ModrinthProject>::Status::NotFound);
        QCOMPARE(client.versions(QStringLiteral("nope"), { QStringLiteral("fabric") }, QStringLiteral("1.21.1")).status,
                 Lookup<QList<ModrinthVersion>>::Status::NotFound);
        // a 404 is an answer, so it is not asked again
        QCOMPARE(network.seen.size(), qsizetype(2));
    }

    void serverErrorsAreRetriedAFewTimesThenReported()
    {
        FakeNetwork network;
        network.script = { { 503, QByteArrayLiteral("busy"), {}, false } };
        ModrinthClient client(quick(), &network);
        const Lookup<ModrinthProject> result = client.project(QStringLiteral("sodium"));
        QCOMPARE(result.status, Lookup<ModrinthProject>::Status::Failed);
        QVERIFY(result.error.contains(QLatin1String("503")));
        QCOMPARE(network.seen.size(), qsizetype(3));  // the first try and two more
    }

    void aServerThatRecoversIsUsed()
    {
        FakeNetwork network;
        network.script = { { 502, {}, {}, false }, { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient client(quick(), &network);
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), qsizetype(2));
    }

    void theRateLimitIsWaitedOutAndRetried()
    {
        FakeNetwork network;
        network.script = { { 429, {}, "7", false }, { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient client(quick(), &network);
        QElapsedTimer timer;
        timer.start();
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), qsizetype(2));
        // the server asked for 7 s, the test cap is 5 ms: the cap wins
        QVERIFY(timer.elapsed() < 2000);
    }

    void retriesAreBounded()
    {
        FakeNetwork network;
        network.script = { { 429, {}, "1", false } };
        ModrinthClient::Config config = quick();
        config.maxRetries = 1;
        ModrinthClient client(config, &network);
        QCOMPARE(client.project(QStringLiteral("sodium")).status, Lookup<ModrinthProject>::Status::Failed);
        QCOMPARE(network.seen.size(), qsizetype(2));
    }

    void aDroppedConnectionIsAFailureNotAHang()
    {
        FakeNetwork network;
        network.script = { { 0, {}, {}, true } };
        ModrinthClient client(quick(), &network);
        const Lookup<ModrinthProject> result = client.project(QStringLiteral("sodium"));
        QCOMPARE(result.status, Lookup<ModrinthProject>::Status::Failed);
        QVERIFY(result.error.contains(QLatin1String("connection refused")));
        QCOMPARE(network.seen.size(), qsizetype(3));
    }

    // Twenty mods without a network used to wait for it twenty times over before the game started.
    void aHostThatDoesNotAnswerIsAskedAboutOneMod()
    {
        QTemporaryDir dir;
        FakeNetwork network;
        network.script = { { 200, fixture(QStringLiteral("project/sodium.json")), {}, false }, { 0, {}, {}, true } };
        ModrinthClient::Config config = quick();
        config.cacheDir = dir.path();
        config.cacheSeconds = 0;
        ModrinthClient client(config, &network);
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        for (const QFileInfo& info : QDir(dir.path()).entryInfoList(QDir::Files)) {
            QFile file(info.filePath());
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-30), QFileDevice::FileModificationTime));
        }
        QVERIFY(!client.project(QStringLiteral("lithium")).ok());
        const qsizetype asked = network.seen.size();
        QCOMPARE(asked, qsizetype(4));
        QVERIFY(!client.project(QStringLiteral("iris")).ok());
        // and what it said a month ago is better than nothing
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), asked);
    }

    void offlineNobodyIsAsked()
    {
        FakeNetwork network;
        ModrinthClient::Config config = quick();
        config.online = false;
        ModrinthClient client(config, &network);
        QCOMPARE(client.project(QStringLiteral("sodium")).status, Lookup<ModrinthProject>::Status::Failed);
        QCOMPARE(network.seen.size(), qsizetype(0));
    }

    void stoppingEndsTheWait()
    {
        FakeNetwork network;
        network.script = { { 0, {}, {}, true } };
        ModrinthClient::Config config = quick();
        config.retryBackoffMs = 60000;
        std::atomic_bool stop = false;
        config.stop = [&stop] { return stop.load(); };
        ModrinthClient client(config, &network);
        QTimer::singleShot(50, this, [&stop] { stop = true; });
        QElapsedTimer waited;
        waited.start();
        QVERIFY(!client.project(QStringLiteral("sodium")).ok());
        QVERIFY(waited.elapsed() < 5000);
        QCOMPARE(network.seen.size(), qsizetype(1));
    }

    void answersThatAreNotWhatTheyShouldBeAreFailures()
    {
        FakeNetwork network;
        network.script = { { 200, QByteArrayLiteral("<html>captive portal</html>"), {}, false } };
        ModrinthClient client(quick(), &network);
        const Lookup<ModrinthProject> project = client.project(QStringLiteral("sodium"));
        QCOMPARE(project.status, Lookup<ModrinthProject>::Status::Failed);
        QVERIFY(project.error.contains(QLatin1String("could not be read")));
        QCOMPARE(client.versions(QStringLiteral("sodium"), { QStringLiteral("fabric") }, QStringLiteral("1.21.1")).status,
                 Lookup<QList<ModrinthVersion>>::Status::Failed);
        // an object where a list should be
        network.script = { { 200, QByteArrayLiteral("{\"id\":\"x\"}"), {}, false } };
        network.seen.clear();
        QCOMPARE(client.versions(QStringLiteral("sodium"), { QStringLiteral("fabric") }, QStringLiteral("1.21.1")).status,
                 Lookup<QList<ModrinthVersion>>::Status::Failed);
    }

    void requestsAreSpacedOut()
    {
        FakeNetwork network;
        network.script = { { 200, QByteArrayLiteral("[]"), {}, false } };
        ModrinthClient::Config config = quick();
        config.minIntervalMs = 120;
        ModrinthClient client(config, &network);
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 3; ++i)
            client.versions(QStringLiteral("x%1").arg(i), { QStringLiteral("fabric") }, QStringLiteral("1.21.1"));
        // the first goes out at once, the other two wait their turn
        QVERIFY2(timer.elapsed() >= 200, qPrintable(QString::number(timer.elapsed())));
        QCOMPARE(network.seen.size(), qsizetype(3));
    }

    void theCacheSavesTheNetwork()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeNetwork network;
        network.script = { { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient::Config config = quick();
        config.cacheDir = dir.filePath(QStringLiteral("cache"));
        ModrinthClient client(config, &network);
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), qsizetype(1));
        QCOMPARE(client.networkRequests(), 1);
        // a new client with the same folder shares it
        FakeNetwork other;
        other.script = network.script;
        ModrinthClient second(config, &other);
        QVERIFY(second.project(QStringLiteral("sodium")).ok());
        QCOMPARE(other.seen.size(), qsizetype(0));
        // another question is a new question
        QVERIFY(second.project(QStringLiteral("lithium")).ok());
        QCOMPARE(other.seen.size(), qsizetype(1));
    }

    void anOldCacheEntryIsRefreshed()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeNetwork network;
        network.script = { { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient::Config config = quick();
        config.cacheDir = dir.filePath(QStringLiteral("cache"));
        config.cacheSeconds = 3600;
        ModrinthClient client(config, &network);
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        // age every file in the cache by two hours
        const QFileInfoList files = QDir(config.cacheDir).entryInfoList(QDir::Files);
        QCOMPARE(files.size(), qsizetype(1));
        QFile file(files.first().filePath());
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(-7200), QFileDevice::FileModificationTime));
        file.close();
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), qsizetype(2));
    }

    void failuresAndMissingProjectsAreNeverCached()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeNetwork network;
        network.script = { { 404, {}, {}, false },
                           { 500, {}, {}, false },
                           { 500, {}, {}, false },
                           { 500, {}, {}, false },
                           { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient::Config config = quick();
        config.cacheDir = dir.filePath(QStringLiteral("cache"));
        ModrinthClient client(config, &network);
        QCOMPARE(client.project(QStringLiteral("sodium")).status, Lookup<ModrinthProject>::Status::NotFound);
        QCOMPARE(client.project(QStringLiteral("sodium")).status, Lookup<ModrinthProject>::Status::Failed);
        QVERIFY(QDir(config.cacheDir).entryList(QDir::Files).isEmpty());
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(QDir(config.cacheDir).entryList(QDir::Files).size(), 1);
    }

    void aDamagedCacheFileIsReplacedNotTrusted()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        FakeNetwork network;
        network.script = { { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient::Config config = quick();
        config.cacheDir = dir.filePath(QStringLiteral("cache"));
        ModrinthClient client(config, &network);
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        const QFileInfoList files = QDir(config.cacheDir).entryInfoList(QDir::Files);
        QCOMPARE(files.size(), qsizetype(1));
        QVERIFY(Testing::writeFile(files.first().filePath(), "this is not json"));
        // the unreadable copy is dropped and the real answer fetched again
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), qsizetype(2));
        // and the cache is whole again
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), qsizetype(2));
        // an empty file counts as no cache at all
        QVERIFY(Testing::writeFile(files.first().filePath(), QByteArray()));
        QVERIFY(client.project(QStringLiteral("sodium")).ok());
        QCOMPARE(network.seen.size(), qsizetype(3));
    }
    void withoutACacheFolderEveryAskGoesOut()
    {
        FakeNetwork network;
        network.script = { { 200, fixture(QStringLiteral("project/sodium.json")), {}, false } };
        ModrinthClient client(quick(), &network);
        client.project(QStringLiteral("sodium"));
        client.project(QStringLiteral("sodium"));
        QCOMPARE(network.seen.size(), qsizetype(2));
    }

    void aJarIsLookedIntoOnceAndAskedForInPieces()
    {
        // an empty zip: the smallest jar there is, and it asks for nothing
        const QByteArray jar = QByteArray("PK\x05\x06", 4) + QByteArray(18, '\0');
        QTemporaryDir dir;
        ModrinthClient::Config config = quick();
        config.cacheDir = dir.path();
        ModrinthFile file;
        file.url = QStringLiteral("https://cdn.example.test/mod.jar");
        file.fileName = QStringLiteral("mod.jar");
        file.sha1 = QString(40, QLatin1Char('a'));
        file.size = jar.size();

        FakeNetwork network;
        network.script = { { 206, jar, {}, false } };
        QVERIFY(ModrinthClient(config, &network).declaredNeeds(file).ok());
        QCOMPARE(network.seen.size(), qsizetype(1));
        QCOMPARE(network.seen.first().rawHeader("Range"), QByteArray("bytes=0-21"));
        // the answer belongs to the hash, so another launch does not ask again
        QVERIFY(ModrinthClient(config, &network).declaredNeeds(file).ok());
        QCOMPARE(network.seen.size(), qsizetype(1));

        // a server that cannot send pieces sends it all
        FakeNetwork whole;
        whole.script = { { 200, jar, {}, false } };
        QVERIFY(ModrinthClient(quick(), &whole).declaredNeeds(file).ok());

        FakeNetwork gone;
        gone.script = { { 404, {}, {}, false } };
        QVERIFY(!ModrinthClient(quick(), &gone).declaredNeeds(file).ok());
        QCOMPARE(gone.seen.size(), qsizetype(1));
        FakeNetwork down;
        down.script = { { 0, {}, {}, true } };
        QVERIFY(!ModrinthClient(quick(), &down).declaredNeeds(file).ok());
        QCOMPARE(down.seen.size(), qsizetype(3));
    }

    void jarsAreLookedIntoSideBySideAndTheOrderOfAnswersChangesNothing()
    {
        const QByteArray big(400 * 1024, 'c');
        // the small file after the classes, as a build lays a jar down; one that fits whole; the small file first
        const QList<QList<std::pair<QByteArray, QByteArray>>> jars = {
            { { "a/Big.class", big }, { "fabric.mod.json", fabricNeeding(">=0.16.0") } },
            { { "fabric.mod.json", fabricNeeding(">=0.16.1") }, { "b/Small.class", QByteArray(2048, 'b') } },
            { { "fabric.mod.json", fabricNeeding(">=0.16.2") }, { "c/Big.class", big } },
        };
        FakeCdn cdn;
        FakeCdn calm;
        QList<ModrinthFile> files;
        for (qsizetype i = 0; i < jars.size(); ++i) {
            const QByteArray jar = storedZip(jars.at(i));
            ModrinthFile file;
            file.url = QStringLiteral("https://cdn.example.test/%1.jar").arg(i);
            file.fileName = QStringLiteral("%1.jar").arg(i);
            file.size = jar.size();
            files.append(file);
            cdn.files.insert(file.url, jar);
            calm.files.insert(file.url, jar);
            // the first one asked for is the last to answer
            cdn.pauseMs.insert(file.url, static_cast<int>(jars.size() - i) * 30);
        }
        ModrinthFile gone;
        gone.url = QStringLiteral("https://cdn.example.test/gone.jar");
        gone.fileName = QStringLiteral("gone.jar");
        gone.size = 5000;
        files.append(gone);

        ModrinthClient client(quick(), &cdn);
        client.lookAhead(files);
        // every first request was out before any answer came
        QCOMPARE(cdn.mostOpen, 4);
        QCOMPARE(cdn.seen.first().rawHeader("Range"),
                 "bytes=" + QByteArray::number(files.first().size - 256 * 1024) + "-" + QByteArray::number(files.first().size - 1));
        // one request for a jar whose small file lies in its end, and for one that fits; a second for the one where it does not
        const auto asked = [&cdn](const ModrinthFile& file) {
            return static_cast<qsizetype>(
                std::count_if(cdn.seen.cbegin(), cdn.seen.cend(), [&](const QNetworkRequest& r) { return r.url().toString() == file.url; }));
        };
        QCOMPARE(asked(files.at(0)), qsizetype(1));
        QCOMPARE(asked(files.at(1)), qsizetype(1));
        QCOMPARE(asked(files.at(2)), qsizetype(2));
        QCOMPARE(asked(gone), qsizetype(1));
        const qsizetype afterLook = cdn.seen.size();

        // the same answers as one jar at a time, and nothing is asked again for them
        ModrinthClient oneByOne(quick(), &calm);
        for (qsizetype i = 0; i < jars.size(); ++i) {
            const Lookup<LoaderNeeds> ahead = client.declaredNeeds(files.at(i));
            const Lookup<LoaderNeeds> alone = oneByOne.declaredNeeds(files.at(i));
            QVERIFY(ahead.ok());
            QVERIFY(alone.ok());
            QCOMPARE(ahead.value.toJson(), alone.value.toJson());
            const QList<LoaderNeeds::Need> needs = ahead.value.byFile.value(QStringLiteral("fabric.mod.json"));
            QCOMPARE(needs.size(), qsizetype(1));
            QCOMPARE(needs.first().anyOf, QStringList(QStringLiteral(">=0.16.%1").arg(i)));
        }
        QCOMPARE(cdn.seen.size(), afterLook);

        // a jar that did not come is asked for again when it is needed, and fails the way it always did
        QVERIFY(!client.declaredNeeds(gone).ok());
        QCOMPARE(cdn.seen.size(), afterLook + 1);
    }

    void parsersRejectWhatTheyShouldNot()
    {
        QVERIFY(!parseModrinthProject("garbage").has_value());
        QVERIFY(!parseModrinthProject("[]").has_value());
        QVERIFY(!parseModrinthProject("{\"slug\":\"x\"}").has_value());
        QVERIFY(!parseModrinthProject("{\"id\":\"x\"}").has_value());
        QVERIFY(!parseModrinthVersions("{}").has_value());
        QVERIFY(!parseModrinthVersions("[{\"name\":\"no id\"}]").has_value());
        QVERIFY(parseModrinthVersions("[]").has_value());
        QVERIFY(parseModrinthVersions("[]")->isEmpty());
    }

    void dependencyTypesAreMapped()
    {
        const QByteArray json =
            R"([{"id":"v1","project_id":"p","version_number":"1","version_type":"release","date_published":"2026-01-02T03:04:05.123456Z",
            "loaders":["fabric"],"game_versions":["1.21.1"],"files":[],"dependencies":[
            {"project_id":"a","dependency_type":"required"},{"project_id":"b","dependency_type":"optional"},
            {"project_id":"c","dependency_type":"incompatible"},{"project_id":"d","dependency_type":"embedded"},{"project_id":"e","dependency_type":"mystery"}]}])";
        const std::optional<QList<ModrinthVersion>> parsed = parseModrinthVersions(json);
        QVERIFY(parsed.has_value());
        const QList<ModrinthDependency> dependencies = parsed->first().dependencies;
        QCOMPARE(dependencies.size(), qsizetype(5));
        QCOMPARE(dependencies.at(0).type, ModrinthDependency::Type::Required);
        QCOMPARE(dependencies.at(1).type, ModrinthDependency::Type::Optional);
        QCOMPARE(dependencies.at(2).type, ModrinthDependency::Type::Incompatible);
        QCOMPARE(dependencies.at(3).type, ModrinthDependency::Type::Embedded);
        QCOMPARE(dependencies.at(4).type, ModrinthDependency::Type::Unknown);
        QVERIFY(parsed->first().published.isValid());
        QVERIFY(parsed->first().primaryFile() == nullptr);
    }

    void aLicenseFallsBackToItsName()
    {
        const std::optional<ModrinthProject> project = parseModrinthProject(
            R"({"id":"i","slug":"s","title":"T","project_type":"mod","license":{"id":"","name":"Custom terms"},"client_side":"optional","server_side":"optional"})");
        QVERIFY(project.has_value());
        QCOMPARE(project->license, QStringLiteral("Custom terms"));
    }
};

PORTAL_TEST_MAIN(ModrinthClientTest)
#include "RuntimeModrinthClient_test.moc"
