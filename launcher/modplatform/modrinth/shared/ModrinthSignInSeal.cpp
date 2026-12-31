// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSignInSeal.h"

#include <QRandomGenerator>
#include <QRegularExpression>

#ifdef PORTAL_SIGN_IN
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/x509.h>
#endif

namespace {

constexpr auto kBase64 = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;

QString newNonce()
{
    quint32 words[4];
    QRandomGenerator::system()->fillRange(words);
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(words), sizeof(words)).toBase64(kBase64));
}

}  // namespace

#ifndef PORTAL_SIGN_IN

struct ModrinthSignInSeal::Key {};

ModrinthSignInSeal::ModrinthSignInSeal() : m_nonce(newNonce()) {}
ModrinthSignInSeal::ModrinthSignInSeal(const QByteArray&, const QString& nonce) : m_nonce(nonce) {}
ModrinthSignInSeal::~ModrinthSignInSeal() = default;

bool ModrinthSignInSeal::ready() const
{
    return false;
}

QString ModrinthSignInSeal::open(const QString&) const
{
    return {};
}

#else

namespace {

using PKey = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using PKeyContext = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;

constexpr int kIv = 12;
constexpr int kTag = 16;
constexpr qsizetype kMostSealed = 4096;
constexpr qsizetype kMostKey = 256;

const unsigned char* bytes(const QByteArray& from)
{
    return reinterpret_cast<const unsigned char*>(from.constData());
}

unsigned char* bytes(QByteArray& to)
{
    return reinterpret_cast<unsigned char*>(to.data());
}

QString publicHalf(EVP_PKEY* key)
{
    unsigned char* der = nullptr;
    const int size = i2d_PUBKEY(key, &der);
    if (size <= 0)
        return {};
    const QString out = QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(der), size).toBase64(kBase64));
    OPENSSL_free(der);
    return out;
}

QByteArray sharedSecret(EVP_PKEY* mine, EVP_PKEY* theirs)
{
    const PKeyContext context(EVP_PKEY_CTX_new(mine, nullptr), &EVP_PKEY_CTX_free);
    size_t size = 0;
    if (!context || EVP_PKEY_derive_init(context.get()) != 1 || EVP_PKEY_derive_set_peer(context.get(), theirs) != 1 ||
        EVP_PKEY_derive(context.get(), nullptr, &size) != 1)
        return {};
    QByteArray out(static_cast<qsizetype>(size), Qt::Uninitialized);
    if (EVP_PKEY_derive(context.get(), bytes(out), &size) != 1)
        return {};
    out.resize(static_cast<qsizetype>(size));
    return out;
}

QByteArray aesKey(const QByteArray& secret)
{
    static const QByteArray info("modrinth-app-auth-v2");
    // The page leaves the salt empty, which HKDF reads as a block of zeros.
    static const QByteArray salt(32, '\0');
    const PKeyContext context(EVP_PKEY_CTX_new_id(EVP_PKEY_HKDF, nullptr), &EVP_PKEY_CTX_free);
    QByteArray out(32, Qt::Uninitialized);
    auto size = static_cast<size_t>(out.size());
    if (!context || EVP_PKEY_derive_init(context.get()) != 1 || EVP_PKEY_CTX_set_hkdf_md(context.get(), EVP_sha256()) != 1 ||
        EVP_PKEY_CTX_set1_hkdf_salt(context.get(), bytes(salt), static_cast<int>(salt.size())) != 1 ||
        EVP_PKEY_CTX_set1_hkdf_key(context.get(), bytes(secret), static_cast<int>(secret.size())) != 1 ||
        EVP_PKEY_CTX_add1_hkdf_info(context.get(), bytes(info), static_cast<int>(info.size())) != 1 ||
        EVP_PKEY_derive(context.get(), bytes(out), &size) != 1 || size != 32)
        return {};
    return out;
}

QByteArray decrypt(const QByteArray& key, const QByteArray& iv, const QByteArray& text, QByteArray tag)
{
    const std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> context(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    QByteArray out(text.size() + kTag, Qt::Uninitialized);
    int size = 0;
    int last = 0;
    if (!context || EVP_DecryptInit_ex(context.get(), EVP_aes_256_gcm(), nullptr, bytes(key), bytes(iv)) != 1 ||
        EVP_DecryptUpdate(context.get(), bytes(out), &size, bytes(text), static_cast<int>(text.size())) != 1 ||
        EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_TAG, kTag, tag.data()) != 1 ||
        EVP_DecryptFinal_ex(context.get(), bytes(out) + size, &last) != 1)
        return {};
    out.resize(size + last);
    return out;
}

}  // namespace

struct ModrinthSignInSeal::Key {
    PKey pair{ nullptr, &EVP_PKEY_free };
};

ModrinthSignInSeal::ModrinthSignInSeal() : m_key(std::make_unique<Key>()), m_nonce(newNonce())
{
    const PKeyContext context(EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr), &EVP_PKEY_CTX_free);
    EVP_PKEY* made = nullptr;
    if (!context || EVP_PKEY_keygen_init(context.get()) != 1 ||
        EVP_PKEY_CTX_set_ec_paramgen_curve_nid(context.get(), NID_X9_62_prime256v1) != 1 || EVP_PKEY_keygen(context.get(), &made) != 1)
        return;
    m_key->pair.reset(made);
    m_publicKey = publicHalf(made);
}

ModrinthSignInSeal::ModrinthSignInSeal(const QByteArray& privateKey, const QString& nonce) : m_key(std::make_unique<Key>()), m_nonce(nonce)
{
    const auto* from = bytes(privateKey);
    m_key->pair.reset(d2i_AutoPrivateKey(nullptr, &from, static_cast<long>(privateKey.size())));
    if (m_key->pair)
        m_publicKey = publicHalf(m_key->pair.get());
}

ModrinthSignInSeal::~ModrinthSignInSeal() = default;

bool ModrinthSignInSeal::ready() const
{
    return m_key->pair && !m_publicKey.isEmpty();
}

QString ModrinthSignInSeal::open(const QString& sealed) const
{
    if (!ready() || sealed.isEmpty() || sealed.size() > kMostSealed)
        return {};
    const auto decoded = QByteArray::fromBase64Encoding(sealed.toLatin1(), kBase64 | QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded)
        return {};
    const QByteArray& all = *decoded;
    if (all.size() < 3 || all.at(0) != 2)
        return {};
    const qsizetype keySize = (static_cast<uchar>(all.at(1)) << 8) | static_cast<uchar>(all.at(2));
    const qsizetype textAt = 3 + keySize + kIv;
    if (keySize == 0 || keySize > kMostKey || all.size() < textAt + kTag)
        return {};

    const QByteArray theirKey = all.mid(3, keySize);
    const auto* from = bytes(theirKey);
    const PKey theirs(d2i_PUBKEY(nullptr, &from, static_cast<long>(theirKey.size())), &EVP_PKEY_free);
    if (!theirs || EVP_PKEY_get_base_id(theirs.get()) != EVP_PKEY_EC)
        return {};
    const QByteArray secret = sharedSecret(m_key->pair.get(), theirs.get());
    const QByteArray key = secret.isEmpty() ? QByteArray() : aesKey(secret);
    if (key.isEmpty())
        return {};
    const QString text = QString::fromUtf8(decrypt(key, all.mid(3 + keySize, kIv), all.mid(textAt, all.size() - textAt - kTag), all.right(kTag)));

    static const QRegularExpression session(QStringLiteral("^mra_[0-9A-Za-z]{32,128}$"));
    const qsizetype dot = text.indexOf(QLatin1Char('.'));
    if (dot < 0 || text.left(dot) != m_nonce)
        return {};
    const QString code = text.mid(dot + 1);
    return session.match(code).hasMatch() ? code : QString();
}

#endif
