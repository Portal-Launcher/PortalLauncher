// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QMetaType>
#include <QVariant>

namespace Portal {

// A QVariant that reaches QML as null. QVariant::fromValue(nullptr) does the
// same, but its header trips a warning that this build treats as an error.
inline QVariant jsNull()
{
    return QVariant(QMetaType::fromType<std::nullptr_t>());
}

}  // namespace Portal
