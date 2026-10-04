// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime tests
 *
 *  Shared helpers. Every test works inside a QTemporaryDir and nothing else:
 *  no windows, no real registry, no elevation, no writes to the fixtures, and
 *  no process is touched except a child the test started itself.
 */
#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <algorithm>
#include <functional>
#include <initializer_list>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <stdlib.h>
#endif

#include "minecraft/runtime/ModrinthSource.h"

namespace Testing {

/** A crash should end the run with an exit code, never with a dialog on somebody's screen. */
inline void keepQuiet()
{
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
}

inline QString dataPath(const QString& name)
{
    return QDir(QStringLiteral(TEST_DATA_DIR)).filePath(name);
}

inline QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

inline bool writeFile(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

/**
 * Answers Modrinth questions from the responses recorded in testdata/modrinth
 * (see tools/fetch_fixtures.cpp). A question that was never recorded fails
 * loudly instead of coming back empty, so a test cannot pass on a guess.
 */
class FixtureModrinth : public Runtime::ModrinthSource {
   public:
    FixtureModrinth() : m_dir(dataPath(QStringLiteral("modrinth")))
    {
        const QJsonObject index = QJsonDocument::fromJson(readFile(QDir(m_dir).filePath(QStringLiteral("index.json")))).object();
        const QJsonObject ids = index.value(QLatin1String("ids")).toObject();
        for (auto it = ids.constBegin(); it != ids.constEnd(); ++it)
            m_slugById.insert(it.key(), it.value().toString());
        for (const QJsonValue& value : index.value(QLatin1String("skipped")).toArray())
            m_skipped.insert(value.toString().section(QStringLiteral(": "), 0, 0));
        for (const QJsonValue& value : index.value(QLatin1String("missing")).toArray())
            missing.insert(value.toString());
    }

    Runtime::Lookup<Runtime::ModrinthProject> project(const QString& idOrSlug) override
    {
        calls.append(QStringLiteral("project ") + idOrSlug);
        const QString slug = m_slugById.value(idOrSlug, idOrSlug);
        if (failing.contains(slug))
            return Runtime::Lookup<Runtime::ModrinthProject>::failed(QStringLiteral("the network is down (test)"));
        if (missing.contains(slug))
            return Runtime::Lookup<Runtime::ModrinthProject>::notFound(QStringLiteral("no such project"));
        const QString path = QDir(m_dir).filePath(QStringLiteral("project/") + slug + QStringLiteral(".json"));
        if (!QFileInfo::exists(path))
            return Runtime::Lookup<Runtime::ModrinthProject>::failed(QStringLiteral("no fixture for project %1").arg(slug));
        const std::optional<Runtime::ModrinthProject> project = Runtime::parseModrinthProject(readFile(path));
        if (!project)
            return Runtime::Lookup<Runtime::ModrinthProject>::failed(QStringLiteral("unreadable fixture for project %1").arg(slug));
        Runtime::ModrinthProject copy = *project;
        if (clientSideOverride.contains(slug))
            copy.clientSide = clientSideOverride.value(slug);
        return Runtime::Lookup<Runtime::ModrinthProject>::success(copy);
    }

    Runtime::Lookup<QList<Runtime::ModrinthVersion>> versions(const QString& idOrSlug,
                                                              const QStringList& loaders,
                                                              const QString& gameVersion) override
    {
        const QString slug = m_slugById.value(idOrSlug, idOrSlug);
        const QString key = slug + QLatin1Char('@') + loaders.join(QLatin1Char('+')) + QLatin1Char('@') + gameVersion;
        calls.append(QStringLiteral("versions ") + key);
        using Result = Runtime::Lookup<QList<Runtime::ModrinthVersion>>;
        if (failing.contains(slug))
            return Result::failed(QStringLiteral("the network is down (test)"));
        if (missing.contains(slug))
            return Result::notFound(QStringLiteral("no such project"));
        const QString path = QDir(m_dir).filePath(QStringLiteral("version/") + key + QStringLiteral(".json"));
        if (QFileInfo::exists(path)) {
            const std::optional<QList<Runtime::ModrinthVersion>> parsed = Runtime::parseModrinthVersions(readFile(path));
            if (!parsed)
                return Result::failed(QStringLiteral("unreadable fixture %1").arg(key));
            QList<Runtime::ModrinthVersion> list = *parsed;
            if (dropTypes.contains(slug)) {
                list.erase(std::remove_if(list.begin(), list.end(),
                                          [&](const Runtime::ModrinthVersion& v) { return v.versionType == dropTypes.value(slug); }),
                           list.end());
            }
            return Result::success(list);
        }
        // the recording tool skips pairs the project does not list, so those answer with nothing
        if (m_skipped.contains(key))
            return Result::success({});
        return Result::failed(QStringLiteral("no fixture for %1").arg(key));
    }

    int count(const QString& prefix) const
    {
        int n = 0;
        for (const QString& call : calls) {
            if (call.startsWith(prefix))
                ++n;
        }
        return n;
    }

    QStringList calls;
    /** slugs Modrinth answers "no such project" for (index.json lists the ones the recorder found missing) */
    QSet<QString> missing;
    /** slugs whose lookups fail as if the network were down */
    QSet<QString> failing;
    /** slug -> value replacing the project's client_side */
    QHash<QString, QString> clientSideOverride;
    /** slug -> version type removed from every answer, to try "only betas" and the like */
    QHash<QString, QString> dropTypes;

   private:
    QString m_dir;
    QHash<QString, QString> m_slugById;
    QSet<QString> m_skipped;
};

}  // namespace Testing

// Qt's own guiless main does everything but silence the crash dialogs.
#define PORTAL_TEST_MAIN(TestClass)             \
    int main(int argc, char** argv)             \
    {                                           \
        Testing::keepQuiet();                   \
        QCoreApplication app(argc, argv);       \
        TestClass test;                         \
        return QTest::qExec(&test, argc, argv); \
    }
