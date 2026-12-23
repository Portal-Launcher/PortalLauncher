// SPDX-License-Identifier: GPL-3.0-only
#include "Vault.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QIODevice>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QtEndian>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

#include <openssl/evp.h>

#include "worldspace/Nbt.h"

namespace WorldKeep {

namespace {

constexpr qsizetype kNonce = 12;
constexpr quint32 kCover = 0x504b4331;  // "PKC1"
// More than any world has, and it keeps a made-up cover from asking for all of the memory.
constexpr int kMostPacks = 20'000;

using Cipher = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

QByteArray nonceOf(quint64 number)
{
    QByteArray out(kNonce, '\0');
    qToBigEndian(number, out.data() + 4);
    return out;
}
const unsigned char* raw(QByteArrayView bytes)
{
    return reinterpret_cast<const unsigned char*>(bytes.data());
}

QByteArray sealWith(const QByteArray& key, const QByteArray& nonce, QByteArrayView about, QByteArrayView plain)
{
    if (key.size() != kKey || plain.size() > std::numeric_limits<int>::max() - 1024)
        return {};
    const Cipher cipher(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    QByteArray out(plain.size() + kTag, Qt::Uninitialized);
    auto* to = reinterpret_cast<unsigned char*>(out.data());
    int n = 0;
    int last = 0;
    const bool ok = cipher && EVP_EncryptInit_ex(cipher.get(), EVP_aes_256_gcm(), nullptr, raw(key), raw(nonce)) == 1
                    && (about.isEmpty() || EVP_EncryptUpdate(cipher.get(), nullptr, &n, raw(about), static_cast<int>(about.size())) == 1)
                    && (plain.isEmpty() || EVP_EncryptUpdate(cipher.get(), to, &n, raw(plain), static_cast<int>(plain.size())) == 1)
                    && EVP_EncryptFinal_ex(cipher.get(), to + plain.size(), &last) == 1
                    && EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_GET_TAG, static_cast<int>(kTag), to + plain.size()) == 1;
    return ok ? out : QByteArray();
}

std::optional<QByteArray> openWith(const QByteArray& key, const QByteArray& nonce, QByteArrayView about, QByteArrayView bytes)
{
    if (key.size() != kKey || bytes.size() < kTag || bytes.size() > std::numeric_limits<int>::max())
        return std::nullopt;
    const Cipher cipher(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    const qsizetype size = bytes.size() - kTag;
    QByteArray out(size, Qt::Uninitialized);
    // Asked for as something that may be written to; it is only read.
    QByteArray tag = bytes.last(kTag).toByteArray();
    auto* to = reinterpret_cast<unsigned char*>(out.data());
    int n = 0;
    int last = 0;
    unsigned char none[16];
    const bool ok = cipher && EVP_DecryptInit_ex(cipher.get(), EVP_aes_256_gcm(), nullptr, raw(key), raw(nonce)) == 1
                    && (about.isEmpty() || EVP_DecryptUpdate(cipher.get(), nullptr, &n, raw(about), static_cast<int>(about.size())) == 1)
                    && (size == 0 || EVP_DecryptUpdate(cipher.get(), to, &n, raw(bytes), static_cast<int>(size)) == 1)
                    && EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_SET_TAG, static_cast<int>(kTag), tag.data()) == 1
                    && EVP_DecryptFinal_ex(cipher.get(), none, &last) == 1;
    if (!ok)
        return std::nullopt;
    return out;
}

QByteArray aboutPiece(const QString& world)
{
    return QByteArrayLiteral("portal piece ") + world.toLatin1() + ' ';
}
QByteArray aboutCover(const QString& world, const QByteArray& mark)
{
    return QByteArrayLiteral("portal cover ") + world.toLatin1() + ' ' + mark;
}
QByteArray aboutPlace(const QString& world, const QByteArray& mark)
{
    return QByteArrayLiteral("portal place ") + world.toLatin1() + ' ' + mark;
}

// Each piece of a save once, with its size.
QList<std::pair<QByteArray, int>> piecesOf(const SaveList& list)
{
    QList<std::pair<QByteArray, int>> out;
    QSet<QByteArray> seen;
    for (const SavedFile& file : list.files) {
        for (qsizetype i = 0; i < file.pieces.size(); i++) {
            const QByteArray& hash = file.pieces.at(i);
            if (!seen.contains(hash)) {
                seen.insert(hash);
                out.append({ hash, static_cast<int>(std::min(kPiece, file.size - i * kPiece)) });
            }
        }
    }
    return out;
}

}  // namespace

QByteArray freshKey()
{
    QByteArray out(kKey, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32*>(out.data()), reinterpret_cast<quint32*>(out.data() + out.size()));
    return out;
}

QByteArray printOf(const QByteArray& key)
{
    return QCryptographicHash::hash(QByteArrayLiteral("portal world key ") + key, QCryptographicHash::Sha256);
}

QByteArray sealed(const QByteArray& key, quint64 number, QByteArrayView about, QByteArrayView plain)
{
    return sealWith(key, nonceOf(number), about, plain);
}
std::optional<QByteArray> opened(const QByteArray& key, quint64 number, QByteArrayView about, QByteArrayView bytes)
{
    return openWith(key, nonceOf(number), about, bytes);
}

QByteArray sealedAlone(const QByteArray& key, QByteArrayView about, QByteArrayView plain)
{
    const QByteArray nonce = freshKey().first(kNonce);
    const QByteArray out = sealWith(key, nonce, about, plain);
    return out.isEmpty() ? out : nonce + out;
}
std::optional<QByteArray> openedAlone(const QByteArray& key, QByteArrayView about, QByteArrayView bytes)
{
    if (bytes.size() < kNonce + kTag)
        return std::nullopt;
    return openWith(key, bytes.first(kNonce).toByteArray(), about, bytes.sliced(kNonce));
}

// ---------------------------------------------------------------------------
// Packs

qint64 Pack::bytes() const
{
    return offset(sizes.size());
}
qint64 Pack::offset(qsizetype index) const
{
    qint64 at = 0;
    for (qsizetype i = 0; i < index; i++)
        at += sizes.at(i) + kTag;
    return at;
}

QJsonObject Pack::json() const
{
    QByteArray hashes;
    QJsonArray numbers;
    for (const QByteArray& one : pieces)
        hashes += one;
    for (const int one : sizes)
        numbers.append(one);
    return { { QStringLiteral("id"), id },
             { QStringLiteral("resource"), resource },
             { QStringLiteral("key"), QString::fromLatin1(key.toBase64()) },
             { QStringLiteral("pieces"), QString::fromLatin1(hashes.toBase64()) },
             { QStringLiteral("sizes"), numbers } };
}

std::optional<Pack> Pack::read(const QJsonObject& json)
{
    Pack out;
    out.id = json.value(QStringLiteral("id")).toString();
    out.resource = json.value(QStringLiteral("resource")).toString();
    out.key = QByteArray::fromBase64(json.value(QStringLiteral("key")).toString().toLatin1());
    const QByteArray hashes = QByteArray::fromBase64(json.value(QStringLiteral("pieces")).toString().toLatin1());
    const QJsonArray numbers = json.value(QStringLiteral("sizes")).toArray();
    if (out.key.size() != kKey || numbers.isEmpty() || hashes.size() != numbers.size() * kMark || (!out.id.isEmpty() && !isPlaceId(out.id)))
        return std::nullopt;
    for (qsizetype i = 0; i < numbers.size(); i++) {
        const int size = numbers.at(i).toInt();
        if (size < 1 || size > kPiece)
            return std::nullopt;
        out.pieces.append(hashes.mid(i * kMark, kMark));
        out.sizes.append(size);
    }
    return out;
}

QList<Pack> packUp(const SaveList& list, const QList<Pack>& there)
{
    QSet<QByteArray> have;
    for (const Pack& one : there) {
        for (const QByteArray& piece : one.pieces)
            have.insert(piece);
    }
    QList<Pack> out;
    qint64 room = 0;
    const auto pieces = piecesOf(list);
    for (const auto& [hash, size] : pieces) {
        if (have.contains(hash))
            continue;
        if (room < size) {
            Pack fresh;
            fresh.key = freshKey();
            out.append(fresh);
            room = kPackBytes;
        }
        out.last().pieces.append(hash);
        out.last().sizes.append(size);
        room -= size;
    }
    return out;
}

qint64 neededOf(const SaveList& list, const QList<Pack>& packs)
{
    QSet<QByteArray> wanted;
    const auto pieces = piecesOf(list);
    for (const auto& [hash, size] : pieces)
        wanted.insert(hash);
    qint64 out = 0;
    for (const Pack& one : packs) {
        for (qsizetype i = 0; i < one.pieces.size(); i++) {
            if (wanted.remove(one.pieces.at(i)))
                out += one.sizes.at(i) + kTag;
        }
    }
    return out;
}

QList<Pack> usedBy(const SaveList& list, const QList<Pack>& packs)
{
    QSet<QByteArray> wanted;
    const auto pieces = piecesOf(list);
    for (const auto& [hash, size] : pieces)
        wanted.insert(hash);
    QList<Pack> out;
    for (const Pack& one : packs) {
        bool any = false;
        for (const QByteArray& piece : one.pieces)
            any = wanted.remove(piece) || any;
        if (any)
            out.append(one);
    }
    return out;
}

PackReader::PackReader(Pack pack, const QString& world, const QList<Kept>& saves) : m_pack(std::move(pack)), m_about(aboutPiece(world)), m_source(saves) {}

QByteArray PackReader::piece(qsizetype index)
{
    if (index == m_last)
        return m_lastBytes;
    const QByteArray& hash = m_pack.pieces.at(index);
    const QByteArray plain = m_source.read(hash);
    // A drive that went bad would put a broken evening where friends take it from.
    if (plain.size() != m_pack.sizes.at(index) || QCryptographicHash::hash(plain, QCryptographicHash::Sha256) != hash)
        return {};
    m_last = index;
    m_lastBytes = sealed(m_pack.key, static_cast<quint64>(index), m_about + hash, plain);
    return m_lastBytes;
}

QByteArray PackReader::read(qint64 from, qint64 length)
{
    QByteArray out;
    out.reserve(static_cast<qsizetype>(length));
    qint64 at = 0;
    for (qsizetype i = 0; i < m_pack.pieces.size() && out.size() < length; i++) {
        const qint64 size = m_pack.sizes.at(i) + kTag;
        if (at + size > from) {
            const QByteArray bytes = piece(i);
            if (bytes.isEmpty())
                return {};
            const qint64 skip = std::max<qint64>(0, from - at);
            out += QByteArrayView(bytes).sliced(skip, std::min<qint64>(size - skip, length - out.size()));
        }
        at += size;
    }
    return out;
}

QByteArray PackReader::sum(const Watch& watch)
{
    QCryptographicHash hash(QCryptographicHash::Md5);
    for (qsizetype i = 0; i < m_pack.pieces.size(); i++) {
        if (watch.stopped())
            return {};
        const QByteArray bytes = piece(i);
        if (bytes.isEmpty())
            return {};
        hash.addData(bytes);
    }
    return hash.result();
}

std::optional<QByteArray> openPiece(const Pack& pack, const QString& world, qsizetype index, QByteArrayView bytes)
{
    if (index < 0 || index >= pack.pieces.size() || bytes.size() != pack.sizes.at(index) + kTag)
        return std::nullopt;
    return opened(pack.key, static_cast<quint64>(index), aboutPiece(world) + pack.pieces.at(index), bytes);
}

// ---------------------------------------------------------------------------
// Covers

QByteArray writeCover(const QByteArray& worldKey, const QString& world, const QByteArray& mark, const Cover& cover)
{
    QByteArray plain;
    {
        QDataStream out(&plain, QIODevice::WriteOnly);
        out.setVersion(QDataStream::Qt_6_0);
        out << kCover << qCompress(cover.list) << static_cast<quint32>(cover.packs.size());
        for (const Pack& one : cover.packs)
            out << one.id.toLatin1() << one.resource.toLatin1() << one.key << one.pieces.join() << one.sizes;
    }
    return sealedAlone(worldKey, aboutCover(world, mark), plain);
}

std::optional<Cover> readCover(const QByteArray& worldKey, const QString& world, const QByteArray& mark, QByteArrayView bytes)
{
    if (bytes.size() > kLongestCover)
        return std::nullopt;
    // Sealed for this save with the world's key: from here on it was written by a launcher of somebody who may. That is
    // no reason to believe the numbers in it.
    const auto plain = openedAlone(worldKey, aboutCover(world, mark), bytes);
    if (!plain)
        return std::nullopt;
    QDataStream in(*plain);
    in.setVersion(QDataStream::Qt_6_0);
    quint32 what = 0;
    quint32 count = 0;
    QByteArray list;
    in >> what >> list >> count;
    if (in.status() != QDataStream::Ok || what != kCover || count > kMostPacks || list.size() < 4)
        return std::nullopt;
    // The first four bytes say how long it gets, and nobody has to keep to that.
    auto plainList = WorldSpace::inflated(QByteArrayView(list).sliced(4), kLongestList);
    if (!plainList)
        return std::nullopt;
    Cover out;
    out.list = std::move(*plainList);
    if (markOf(out.list) != mark)
        return std::nullopt;
    const auto save = readList(out.list);
    if (!save || save->world != world)
        return std::nullopt;
    QHash<QByteArray, int> wanted;
    const auto pieces = piecesOf(*save);
    for (const auto& [hash, size] : pieces)
        wanted.insert(hash, size);
    for (quint32 i = 0; i < count; i++) {
        Pack one;
        QByteArray id;
        QByteArray resource;
        QByteArray hashes;
        quint32 told = 0;
        in >> id >> resource >> one.key >> hashes >> told;
        one.id = QString::fromLatin1(id);
        one.resource = QString::fromLatin1(resource);
        if (in.status() != QDataStream::Ok || !isPlaceId(one.id) || (!one.resource.isEmpty() && !isPlaceId(one.resource)) || one.key.size() != kKey || told == 0
            || hashes.size() != static_cast<qint64>(told) * kMark)
            return std::nullopt;
        // There are as many as there are pieces, whatever the number before them says.
        for (qsizetype at = 0; at < hashes.size() / kMark; at++) {
            const QByteArray hash = hashes.mid(at * kMark, kMark);
            qint32 size = 0;
            in >> size;
            if (in.status() != QDataStream::Ok || size < 1 || size > kPiece)
                return std::nullopt;
            one.sizes.append(size);
            if (const auto it = wanted.constFind(hash); it != wanted.cend() && *it == size)
                wanted.erase(it);
            one.pieces.append(hash);
        }
        out.packs.append(one);
    }
    // One that leaves a piece out is as good as none.
    if (!in.atEnd() || !wanted.isEmpty())
        return std::nullopt;
    return out;
}

bool isPlaceId(const QString& id)
{
    static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9_-]{4,200}$"));
    return shape.match(id).hasMatch();
}

QString writePlace(const QByteArray& worldKey, const QString& world, const QByteArray& mark, const Place& place)
{
    return QString::fromLatin1(sealedAlone(worldKey, aboutPlace(world, mark), (place.id + QLatin1Char(' ') + place.resource).toLatin1())
                                   .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

std::optional<Place> readPlace(const QByteArray& worldKey, const QString& world, const QByteArray& mark, const QString& word)
{
    const auto plain = openedAlone(worldKey, aboutPlace(world, mark), QByteArray::fromBase64(word.toLatin1(), QByteArray::Base64UrlEncoding));
    if (!plain)
        return std::nullopt;
    const QString text = QString::fromLatin1(*plain);
    const Place out{ text.section(QLatin1Char(' '), 0, 0), text.section(QLatin1Char(' '), 1) };
    if (!isPlaceId(out.id) || (!out.resource.isEmpty() && !isPlaceId(out.resource)))
        return std::nullopt;
    return out;
}

QList<Stretch> stretches(const Cover& cover, const QList<QByteArray>& missing, qint64 most)
{
    QSet<QByteArray> wanted(missing.cbegin(), missing.cend());
    QList<Stretch> out;
    for (qsizetype p = 0; p < cover.packs.size() && !wanted.isEmpty(); p++) {
        const Pack& pack = cover.packs.at(p);
        qint64 at = 0;
        bool open = false;
        for (qsizetype i = 0; i < pack.pieces.size(); i++) {
            const qint64 size = pack.sizes.at(i) + kTag;
            if (!wanted.remove(pack.pieces.at(i))) {
                open = false;
            } else {
                if (!open || out.last().length + size > most)
                    out.append(Stretch{ p, at, 0, {} });
                open = true;
                out.last().length += size;
                out.last().pieces.append(i);
            }
            at += size;
        }
    }
    return out;
}

}  // namespace WorldKeep
