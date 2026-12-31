// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

#include <memory>

// One sign-in's own lock. Modrinth's page gets the open half of a key made for this sign-in and a number that is used
// once, and locks the new session with it: only the launcher that asked can open it, and an answer to any other
// sign-in does not fit. This is the second version of the page's launcher sign-in, the one the Modrinth App uses.
//
// The answer is base64url: 2, the length of a public key (2 bytes), that key, 12 bytes of iv, then AES-256-GCM text
// with its tag. The AES key is HKDF-SHA256 over what the two keys share, and the text is "<nonce>.<session>".
class ModrinthSignInSeal {
   public:
    ModrinthSignInSeal();
    ~ModrinthSignInSeal();
    // A key somebody else made (PKCS#8), for the test.
    ModrinthSignInSeal(const QByteArray& privateKey, const QString& nonce);

    // False in a build without OpenSSL, or when no key could be made.
    bool ready() const;
    QString publicKey() const { return m_publicKey; }
    QString nonce() const { return m_nonce; }

    // The session in an answer, or nothing when it was not made for this sign-in.
    QString open(const QString& sealed) const;

   private:
    struct Key;
    std::unique_ptr<Key> m_key;
    QString m_publicKey;
    QString m_nonce;
};
