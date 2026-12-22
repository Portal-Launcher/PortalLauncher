// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFile>
#include <QString>

#include "Sink.h"

namespace Net {

// Writes a download to `<file>.part` and gives it its name once it is whole. What has arrived is kept when
// the download is cut off, and the next try asks only for the rest; a server that cannot do that sends
// everything and the file is started over.
//
// Nothing here says whether the contents are right: the parts may even come from two versions of the file.
// Whoever uses this compares the finished file with its published sum, off the interface thread, and calls
// startOver() first when there is none to compare with.
class ResumableSink : public Sink {
   public:
    explicit ResumableSink(QString filename);

    static QString partOf(const QString& filename);
    static void startOver(const QString& filename);

    InitResult init(QNetworkRequest& request) override;
    Result<> begin(QNetworkReply& reply) override;
    Result<> write(const QByteArray& data) override;
    Result<> finalize(QNetworkReply& reply) override;
    void abort() override;
    bool hasLocalData() override;
    qint64 resumedFrom() const override { return m_from; }
    bool keepsFile() const override { return true; }

    // What a server's answer to "the rest, please" means for the bytes that are here.
    enum class Answer {
        Append,   // it is the rest
        Restart,  // it is the whole file
        Discard,  // what is here does not fit the file any more
        Ignore,   // an error page or a redirect, which is no part of the file
    };
    static Answer answerFor(int status, const QByteArray& contentRange, qint64 had);

   private:
    QString m_filename;
    QFile m_file;
    // Bytes that were here before this try, and how many of them this try builds on.
    qint64 m_had = 0;
    qint64 m_from = 0;
    Answer m_answer = Answer::Ignore;
};

}  // namespace Net
