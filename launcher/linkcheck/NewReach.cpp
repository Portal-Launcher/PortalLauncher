// SPDX-License-Identifier: GPL-3.0-only
#include "NewReach.h"

#include <QFile>

#include "ClassFile.h"
#include "ZipWalk.h"

namespace LinkCheck {

namespace {

constexpr int DEEPEST = 4;

Reaches reachOf(const Asked& asked)
{
    if (asked.field)
        return {};
    const QByteArrayView owner = asked.owner;
    const QByteArrayView name = asked.name;
    if (owner == "java/lang/ProcessBuilder")
        return Reach::Programs;
    if (owner == "java/lang/Runtime" || owner == "java/lang/System") {
        if (name == "exec")
            return Reach::Programs;
        if (name == "load" || name == "loadLibrary")
            return Reach::Code;
        return {};
    }
    if ((owner == "java/net/URLClassLoader" && name == "<init>") || (owner.endsWith("ClassLoader") && name == "defineClass"))
        return Reach::Code;
    // The game's own names, and what Fabric and the older Forge call them.
    if (owner == "net/minecraft/client/User" && (name == "getAccessToken" || name == "getSessionId" || name == "m_92547_" || name == "m_92544_"))
        return Reach::SignIn;
    if (owner == "net/minecraft/class_320" && (name == "method_1674" || name == "method_1675"))
        return Reach::SignIn;
    return {};
}

Reaches look(QByteArrayView zip, int depth, bool* whole)
{
    Reaches out;
    QByteArray room;
    const bool end = walkZip(zip, [&](const ZipFile& file) {
        const bool jar = file.name.endsWith(".jar");
        if (!jar && !file.name.endsWith(".class"))
            return true;
        const QByteArrayView bytes = file.read(&room);
        if (jar) {
            if (bytes.isEmpty() || depth >= DEEPEST)
                *whole = false;
            else
                out |= look(bytes, depth + 1, whole);
            return true;
        }
        QByteArrayView name;
        Shape shape;
        if (bytes.isEmpty() || !readClass(bytes, &name, &shape, [&out](const Asked& asked) { out |= reachOf(asked); }))
            *whole = false;
        return true;
    });
    if (!end)
        *whole = false;
    return out;
}

Reaches reachOfFile(const QString& path, bool* whole)
{
    QFile file(path);
    *whole = file.open(QIODevice::ReadOnly);
    if (!*whole)
        return {};
    const QByteArray bytes = file.readAll();
    return look(bytes, 0, whole);
}

}  // namespace

Reaches reachOf(QByteArrayView jar, bool* whole)
{
    *whole = true;
    return look(jar, 0, whole);
}

Reaches newReach(const QString& oldPath, const QString& newPath)
{
    bool whole = false;
    const Reaches fresh = reachOfFile(newPath, &whole);
    if (!fresh)
        return {};
    const Reaches old = reachOfFile(oldPath, &whole);
    return whole ? fresh & ~old : Reaches();
}

}  // namespace LinkCheck
