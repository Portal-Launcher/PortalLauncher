#pragma once
#include <QByteArray>
#include <QFile>

namespace GZip {

// Far above any level.dat. A file that unpacks to more is taken for a damaged one.
constexpr qsizetype UNZIP_LIMIT = 256 * 1024 * 1024;

bool unzip(const QByteArray& compressedBytes, QByteArray& uncompressedBytes, qsizetype limit = UNZIP_LIMIT);
bool zip(const QByteArray& uncompressedBytes, QByteArray& compressedBytes);
QString readGzFileByBlocks(QFile* source, std::function<bool(const QByteArray&)> handleBlock);

}  // namespace GZip
