// SPDX-License-Identifier: GPL-3.0-only
#include "PlayerSignature.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QTimeZone>

#ifdef PORTAL_SIGN_IN
#include <openssl/evp.h>
#include <openssl/x509.h>
#endif

#include <memory>

namespace PortalAccount {

QByteArray pemBody(const QString& pem)
{
    static const QRegularExpression marks(QStringLiteral("-----[A-Z ]+-----|\\s"));
    QString text = pem;
    return QByteArray::fromBase64(text.remove(marks).toLatin1());
}

qint64 exactMilliseconds(const QString& time)
{
    static const QRegularExpression shape(QStringLiteral("^(\\d{4}-\\d\\d-\\d\\dT\\d\\d:\\d\\d:\\d\\d)(?:\\.(\\d{1,9}))?Z$"));
    const auto match = shape.match(time.trimmed());
    if (!match.hasMatch())
        return 0;
    // Read as UTC from the start. Read as this PC's time first, an hour that the clocks skip here in
    // spring does not exist, though it does in UTC.
    const QString stamp = match.captured(1);
    const QDate day = QDate::fromString(stamp.left(10), QStringLiteral("yyyy-MM-dd"));
    const QTime timeOfDay = QTime::fromString(stamp.mid(11), QStringLiteral("HH:mm:ss"));
    if (!day.isValid() || !timeOfDay.isValid())
        return 0;
    const QDateTime whole(day, timeOfDay, QTimeZone::UTC);
    const QString fraction = match.captured(2).leftJustified(3, QLatin1Char('0')).left(3);
    return whole.toMSecsSinceEpoch() + fraction.toLongLong();
}

std::optional<PlayerCertificate> readCertificate(const QJsonObject& answer)
{
    const QJsonObject pair = answer.value(QStringLiteral("keyPair")).toObject();
    PlayerCertificate out;
    out.privateKey = pemBody(pair.value(QStringLiteral("privateKey")).toString());
    out.publicKey = QString::fromLatin1(pemBody(pair.value(QStringLiteral("publicKey")).toString()).toBase64());
    out.expires = exactMilliseconds(answer.value(QStringLiteral("expiresAt")).toString());
    out.signature = answer.value(QStringLiteral("publicKeySignatureV2")).toString();
    if (out.privateKey.isEmpty() || out.publicKey.isEmpty() || out.expires <= 0 || out.signature.isEmpty())
        return std::nullopt;
    return out;
}

QByteArray signInText(const QString& audience, const QString& challenge, const QString& profileId)
{
    return QStringLiteral("Portal Launcher sign-in\n%1\n%2\n%3").arg(audience, challenge, profileId).toUtf8();
}

#ifndef PORTAL_SIGN_IN

bool canSign()
{
    return false;
}
QByteArray sign(const QByteArray&, const QByteArray&)
{
    return {};
}

#else

bool canSign()
{
    return true;
}

QByteArray sign(const QByteArray& privateKey, const QByteArray& text)
{
    // Mojang labels the key "RSA PRIVATE KEY" and sends PKCS#8 inside; this reads either.
    const auto* from = reinterpret_cast<const unsigned char*>(privateKey.constData());
    const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(d2i_AutoPrivateKey(nullptr, &from, static_cast<long>(privateKey.size())),
                                                                  &EVP_PKEY_free);
    const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    if (!key || !context || EVP_PKEY_get_base_id(key.get()) != EVP_PKEY_RSA)
        return {};
    if (EVP_DigestSignInit(context.get(), nullptr, EVP_sha256(), nullptr, key.get()) != 1)
        return {};
    const auto* data = reinterpret_cast<const unsigned char*>(text.constData());
    const auto size = static_cast<size_t>(text.size());
    size_t length = 0;
    if (EVP_DigestSign(context.get(), nullptr, &length, data, size) != 1)
        return {};
    QByteArray out(static_cast<qsizetype>(length), Qt::Uninitialized);
    if (EVP_DigestSign(context.get(), reinterpret_cast<unsigned char*>(out.data()), &length, data, size) != 1)
        return {};
    out.truncate(static_cast<qsizetype>(length));
    return out;
}

#endif

}  // namespace PortalAccount
