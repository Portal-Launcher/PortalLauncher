// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QByteArrayView>

#include <functional>

// Goes through the files of a jar that is in memory, or mapped there. A pack has two hundred thousand classes, half of
// them in jars inside jars, so nothing is written to the disk and nothing is unpacked that nobody asked for.
namespace LinkCheck {

struct ZipFile {
    QByteArrayView name;
    quint32 size = 0;  // unpacked

   private:
    QByteArrayView m_packed;
    int m_how = 0;
    friend bool walkZip(QByteArrayView, const std::function<bool(const ZipFile&)>&);

   public:
    // Empty when it is damaged. `into` is used again from file to file, which saves asking for memory each time.
    QByteArrayView read(QByteArray* into) const;
};

// False when the jar cannot be followed to its end. `take` says whether to go on.
bool walkZip(QByteArrayView zip, const std::function<bool(const ZipFile&)>& take);

}  // namespace LinkCheck
