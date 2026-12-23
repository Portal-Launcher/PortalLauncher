// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 flowln <flowlnlnln@gmail.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "FileSink.h"
#include <expected>

#include "FileSystem.h"
#include "SystemWords.h"

#include "net/Logging.h"
#ifndef LAUNCHER_NO_STORE
#include "store/StoreGuard.h"
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <algorithm>

namespace Net {

namespace {

// A file that cannot be saved is nearly always a full drive or a folder something will not let Portal
// write to. This says which, names the folder and what to do, and keeps the system's words for the log.
QString saveProblem(const QString& path, QFileDevice::FileError error, const QString& detail, qint64 needed = 0)
{
    const QString folderPath = QFileInfo(path).absolutePath();
    const QString folder = QDir::toNativeSeparators(folderPath);
    const QStorageInfo drive(folderPath);
    // Less than a megabyte left is full for anything a launcher downloads.
    const qint64 room = std::max<qint64>(needed, 1024 * 1024);
    if (drive.isValid() && drive.isReady() && drive.bytesAvailable() >= 0 && drive.bytesAvailable() < room)
        return QCoreApplication::translate("Net::FileSink", "The drive is full, so nothing more could be saved in %1. Free some space on %2, then try again.")
            .arg(folder, QDir::toNativeSeparators(drive.rootPath()));
    if (error == QFileDevice::PermissionsError || detail.contains(QLatin1String("denied"), Qt::CaseInsensitive))
        return (OnWindows ? QCoreApplication::translate("Net::FileSink",
                                                        "Access to %1 was denied (%2). An antivirus or Windows Controlled Folder Access may be "
                                                        "blocking the folder: allow Portal there, then try again.")
                          : QCoreApplication::translate("Net::FileSink",
                                                        "Access to %1 was denied (%2). Check that the folder belongs to you and that you may "
                                                        "write to it, then try again."))
            .arg(folder, detail);
    return QCoreApplication::translate("Net::FileSink", "A file could not be saved in %1 (%2). Check that the drive is connected and has room, then try again.")
        .arg(folder, detail);
}

}  // namespace

auto FileSink::init(QNetworkRequest& request) -> InitResult
{
    auto result = initCache(request);
    if (!result || *result != InitType::Ok) {
        return result;
    }

    // create a new save file and open it for writing
    if (!FS::ensureFilePathExists(m_filename)) {
        qCCritical(taskNetLogC) << "Could not create folder for " + m_filename;
        return std::unexpected(saveProblem(m_filename, QFileDevice::OpenError, QStringLiteral("the folder could not be made")));
    }

    m_wroteAnyData = false;
#ifndef LAUNCHER_NO_STORE
    // A mod several instances share cannot be written to; this name of it gets the new file, the others keep theirs.
    StoreGuard::letGo(m_filename);
#endif
    m_outputFile.reset(new PSaveFile(m_filename));
    if (!m_outputFile->open(QIODevice::WriteOnly)) {
        qCCritical(taskNetLogC) << "Could not open" << m_filename << "for writing:" << m_outputFile->errorString();
        return std::unexpected(saveProblem(m_filename, m_outputFile->error(), m_outputFile->errorString()));
    }

    initAllValidators();
    return InitType::Ok;
}

auto FileSink::write(const QByteArray& data) -> Result<>
{
    writeAllValidators(data);
    if (auto fine = askAllValidators(); !fine) {
        m_outputFile->cancelWriting();
        m_outputFile.reset();
        m_wroteAnyData = false;
        return fine;
    }
    if (m_outputFile->write(data) != data.size()) {
        QString error;
        if (m_outputFile->error() == QFileDevice::NoError) {
            error = QString("Failed writing into %1: Validators failed").arg(m_filename);
            qCCritical(taskNetLogC) << error;
        } else {
            qCCritical(taskNetLogC) << "Failed writing into" << m_filename << ":" << m_outputFile->errorString();
            error = saveProblem(m_filename, m_outputFile->error(), m_outputFile->errorString(), data.size());
        }
        m_outputFile->cancelWriting();
        m_outputFile.reset();
        m_wroteAnyData = false;
        return std::unexpected(error);
    }

    m_wroteAnyData = true;
    return {};
}

void FileSink::abort()
{
    if (m_outputFile) {
        m_outputFile->cancelWriting();
    }
    failAllValidators();
}

auto FileSink::finalize(QNetworkReply& reply) -> Result<>
{
    bool gotFile = false;
    QVariant statusCodeV = reply.attribute(QNetworkRequest::HttpStatusCodeAttribute);
    bool validStatus = false;
    int statusCode = statusCodeV.toInt(&validStatus);
    if (validStatus) {
        // this leaves out 304 Not Modified
        gotFile = statusCode == 200 || statusCode == 203;
    }

    // if we wrote any data to the save file, we try to commit the data to the real file.
    // if it actually got a proper file, we write it even if it was empty
    if (gotFile || m_wroteAnyData) {
        // ask validators for data consistency
        // we only do this for actual downloads, not 'your data is still the same' cache hits
        auto result = finalizeAllValidators();
        if (!result) {
            return result;
        }

        // nothing went wrong...
        if (!m_outputFile->commit()) {
            qCCritical(taskNetLogC) << "Failed to commit changes to" << m_filename << ":" << m_outputFile->errorString();
            const QString error = saveProblem(m_filename, m_outputFile->error(), m_outputFile->errorString());
            m_outputFile->cancelWriting();
            return std::unexpected(error);
        }
    }

    // then get rid of the save file
    m_outputFile.reset();

    return finalizeCache(reply);
}

bool FileSink::hasLocalData()
{
    QFileInfo info(m_filename);
    return info.exists() && info.size() != 0;
}
}  // namespace Net
