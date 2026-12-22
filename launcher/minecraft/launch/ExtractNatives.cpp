/* Copyright 2013-2021 MultiMC Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "ExtractNatives.h"
#include <launch/LaunchTask.h>
#include <minecraft/MinecraftInstance.h>

#include <QDir>
#include "FileSystem.h"
#include "Result.h"
#include "archive/ArchiveReader.h"
#include "archive/Unpack.h"

#ifdef major
#undef major
#endif
#ifdef minor
#undef minor
#endif

static QString replaceSuffix(QString target, const QString& suffix, const QString& replacement)
{
    if (!target.endsWith(suffix)) {
        return target;
    }
    target.resize(target.length() - suffix.length());
    return target + replacement;
}

static Result<> unzipNatives(QString source, QString targetFolder, bool applyJnilibHack)
{
    QStringList names;
    if (applyJnilibHack) {
        MMCZip::ArchiveReader zip(source);
        TRY(zip.collectFiles())
        names = zip.getFiles();
    }
    MMCZip::UnpackJob job;
    job.archive = source;
    job.target = targetFolder;
    // A pack can bring natives of its own.
    job.source = ArchiveRules::Source::Stranger;
    job.rename = [&names](const QString& path) {
        // About the jar, not for the game; signed jars have the same names there twice over.
        if (path.compare(QLatin1String("META-INF"), Qt::CaseInsensitive) == 0 || path.startsWith(QLatin1String("META-INF/"), Qt::CaseInsensitive)) {
            return QString();
        }
        const QString renamed = replaceSuffix(path, ".jnilib", ".dylib");
        return names.contains(path) && !names.contains(renamed) ? renamed : path;
    };
    TRY(MMCZip::unpack(job))
    return {};
}

void ExtractNatives::executeTask()
{
    auto instance = m_parent->instance();
    auto toExtract = instance->getNativeJars();
    if (toExtract.isEmpty()) {
        emitSucceeded();
        return;
    }

    auto outputPath = instance->getNativePath();
    FS::ensureFolderPathExists(outputPath);
    auto javaVersion = instance->getJavaVersion();
    bool jniHackEnabled = javaVersion.major() >= 8;
    for (const auto& source : toExtract) {
        if (const auto result = unzipNatives(source, outputPath, jniHackEnabled); !result) {
            const char* reason = QT_TR_NOOP("Couldn't extract native jar '%1' to destination '%2': %3");
            emit logLine(QString(reason).arg(source, outputPath, result.error()), MessageLevel::Fatal);
            emitFailed(tr(reason).arg(source, outputPath, result.error()));
            return;
        }
    }
    emitSucceeded();
}

void ExtractNatives::finalize()
{
    auto instance = m_parent->instance();
    QString target_dir = FS::PathCombine(instance->instanceRoot(), "natives/");
    QDir dir(target_dir);
    dir.removeRecursively();
}
