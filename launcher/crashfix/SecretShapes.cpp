// SPDX-License-Identifier: GPL-3.0-only
#include "SecretShapes.h"

namespace SecretShapes {

const QList<QRegularExpression>& tokens()
{
    static const QList<QRegularExpression> shapes = {
        QRegularExpression(QStringLiteral("eyJ[A-Za-z0-9_-]{8,}+\\.[A-Za-z0-9_-]{8,}+(?:\\.[A-Za-z0-9_-]*+)*")),
        QRegularExpression(QStringLiteral("(?<![A-Za-z0-9+/])E[wW][A-Za-z0-9+/]{120,}+={0,2}")),
        QRegularExpression(QStringLiteral("\\bM\\.[CR]\\d{2,4}_[A-Za-z0-9.!*$_-]{20,}+")),
        QRegularExpression(QStringLiteral("\\b(?:gh[pousr]_[A-Za-z0-9]{20,}+|github_pat_\\w{20,}+|mr[apo]_[A-Za-z0-9]{20,}+)")),
        QRegularExpression(QStringLiteral("\\$2[aby]\\$10\\$[./A-Za-z0-9]{50,}+")),
    };
    return shapes;
}

const QRegularExpression& webhook()
{
    static const QRegularExpression shape(
        QStringLiteral("https?://(?:[a-z]{2,10}\\.)?discord(?:app)?\\.com/api/(?:v\\d{1,3}/)?webhooks/\\d{10,25}/[A-Za-z0-9_-]{30,}+"),
        QRegularExpression::CaseInsensitiveOption);
    return shape;
}

const QRegularExpression& discordBot()
{
    // The bot's number, a time and a signature. The digit keeps out names in code with two dots in them.
    static const QRegularExpression shape(QStringLiteral(
        "(?<![A-Za-z0-9_.-])(?=[A-Za-z_-]*+[0-9])[MNO][A-Za-z0-9_-]{22,27}\\.[A-Za-z0-9_-]{6}\\.[A-Za-z0-9_-]{27,45}(?![A-Za-z0-9_.-])"));
    return shape;
}

const QRegularExpression& passwordInAddress()
{
    static const QRegularExpression shape(QStringLiteral("(://[^\\s/:@<]++:)([^\\s/@<]++)@"));
    return shape;
}

const QRegularExpression& privateKey()
{
    static const QRegularExpression shape(QStringLiteral("-----BEGIN (?:[A-Z0-9]{1,12} ){0,3}PRIVATE KEY(?: BLOCK)?-----"));
    return shape;
}

}  // namespace SecretShapes
