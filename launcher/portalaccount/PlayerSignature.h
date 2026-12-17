// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

// How a launcher proves to Portal which Minecraft account it belongs to, without showing it the
// account's token: Mojang gives every player a key pair (the one that signs chat), and Portal asks
// for a signature made with it.
namespace PortalAccount {

struct PlayerCertificate {
    QByteArray privateKey;  // DER, never leaves this PC
    QString publicKey;      // base64 of the DER
    qint64 expires = 0;     // ms since epoch, exactly as Mojang signed it
    QString signature;      // Mojang's, over the three above and the player's id
};

// Mojang's answer to POST /player/certificates. Nothing when a part is missing.
std::optional<PlayerCertificate> readCertificate(const QJsonObject& answer);

// The milliseconds of a time like 2026-12-17T05:29:15.068191700Z, cut and never rounded: one off and
// Mojang's signature over it no longer matches. 0 when it is not a time.
qint64 exactMilliseconds(const QString& time);

// Key text between BEGIN and END lines, decoded.
QByteArray pemBody(const QString& pem);

// The text a launcher signs. `audience` is the service's own name, so a signature made for one
// server is worth nothing at another.
QByteArray signInText(const QString& audience, const QString& challenge, const QString& profileId);

// False in a build without OpenSSL. Nobody can sign in with one.
bool canSign();

// RSA with SHA-256, PKCS#1 v1.5. Empty when the key cannot be read.
QByteArray sign(const QByteArray& privateKey, const QByteArray& text);

}  // namespace PortalAccount
