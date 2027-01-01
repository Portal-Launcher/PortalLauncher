// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFile>

#include <memory>

#include "Sink.h"

namespace Net {

// One stretch of a file on a server, written to its own place in a file here. The server has to answer with exactly that
// stretch of exactly the file the others came from: anything else is an error before a byte of it is kept.
class RangeSink : public Sink {
   public:
    // What every part of one file has in common. The first answer fills it in.
    struct File {
        qint64 size = -1;
        QByteArray tag;
        qint64 received = 0;
    };

    // `path` exists already. Nothing is written past `size` bytes from `to`.
    RangeSink(std::shared_ptr<File> file, qint64 from, qint64 size, QString path, qint64 to);
    ~RangeSink() override = default;

    InitResult init(QNetworkRequest& request) override;
    Result<> begin(QNetworkReply& reply) override;
    Result<> write(const QByteArray& data) override;
    Result<> finalize(QNetworkReply& reply) override;
    void abort() override { m_out.close(); }

    auto hasLocalData() -> bool override { return false; }
    bool keepsFile() const override { return true; }

    // Whether "bytes 0-99/4096" is the stretch that was asked for, and what it says of the whole file's size.
    static bool fits(const QByteArray& contentRange, qint64 from, qint64 size, qint64* whole);

   private:
    std::shared_ptr<File> m_file;
    qint64 m_from;
    qint64 m_size;
    qint64 m_to;
    qint64 m_written = 0;
    bool m_right = false;
    bool m_secure = false;
    QFile m_out;
};

}  // namespace Net
