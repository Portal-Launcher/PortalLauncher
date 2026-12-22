// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCoreApplication>
#include <QtGlobal>
#include <expected>

#include "Validator.h"

namespace Net {
// Stops a download that is larger than it was said to be, before it has filled the drive.
class SizeValidator : public Validator {
   public:
    explicit SizeValidator(qint64 most) : m_most(most) {}

    void init() override { m_got = 0; }
    void write(const QByteArray& data) override { m_got += data.size(); }
    void abort() override {}
    Result<> validate() override { return soFar(); }
    Result<> soFar() const override
    {
        if (m_got > m_most)
            return std::unexpected(QCoreApplication::translate("Net::SizeValidator", "The file is larger than the site says it is, so the download was stopped."));
        return {};
    }

   private:
    qint64 m_most;
    qint64 m_got = 0;
};
}  // namespace Net
