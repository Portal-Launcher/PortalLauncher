// SPDX-License-Identifier: GPL-3.0-only
#include <QDateTime>
#include <QTest>

#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/auth/Parsers.h"
#include "minecraft/auth/steps/MSAStep.h"

// What an answer of Microsoft or Minecraft may change about an account: a passing fault costs nobody their sign-in, or the game
// they own.
class SignInTest : public QObject {
    Q_OBJECT

   private slots:
    void onlyThreeWordsEndASignIn()
    {
        for (const char* over : { "invalid_grant", "interaction_required", "consent_required" })
            QVERIFY2(MSAStep::stateOfRefusal(QString::fromLatin1(over)) == AccountTaskState::STATE_FAILED_HARD, over);
        for (const char* passing : { "", "temporarily_unavailable", "server_error", "invalid_client", "invalid_request", "slow_down" })
            QVERIFY2(MSAStep::stateOfRefusal(QString::fromLatin1(passing)) == AccountTaskState::STATE_FAILED_SOFT, passing);
    }

    // An error is JSON as well, and is no list of what the account owns.
    void anErrorTakesNoGameAway()
    {
        MinecraftEntitlement known;
        known.ownsMinecraft = true;
        known.canPlayMinecraft = true;
        known.validity = Validity::Assumed;

        QVERIFY(!Parsers::parseMinecraftEntitlements(R"({"path":"/entitlements/license","errorMessage":"busy"})", known));
        QVERIFY(!Parsers::parseMinecraftEntitlements("<html>busy</html>", known));
        QVERIFY(known.ownsMinecraft);
        QVERIFY(known.validity == Validity::Assumed);

        // An empty list is an answer.
        QVERIFY(Parsers::parseMinecraftEntitlements(R"({"items":[],"keyId":"1"})", known));
        QVERIFY(!known.ownsMinecraft);
        QVERIFY(known.validity == Validity::Certain);

        QVERIFY(Parsers::parseMinecraftEntitlements(R"({"items":[{"name":"product_minecraft"},{"name":"game_minecraft"}]})", known));
        QVERIFY(known.ownsMinecraft);
        QVERIFY(known.canPlayMinecraft);
    }

    // Play is blocked for an account without the game, so that has to be Minecraft's own word.
    void aMissingGameIsAskedAboutAgain()
    {
        const MinecraftAccountPtr account = MinecraftAccount::createBlankMSA();
        AccountData* data = account->accountData();
        data->validity_ = Validity::Certain;
        data->yggdrasilToken.issueInstant = QDateTime::currentDateTimeUtc();
        data->yggdrasilToken.notAfter = QDateTime::currentDateTimeUtc().addDays(1);

        QVERIFY(account->shouldRefresh());
        data->minecraftEntitlement.validity = Validity::Certain;
        QVERIFY(!account->shouldRefresh());
        data->minecraftEntitlement.ownsMinecraft = true;
        data->minecraftEntitlement.validity = Validity::Assumed;
        QVERIFY(!account->shouldRefresh());
    }
};

QTEST_GUILESS_MAIN(SignInTest)

#include "SignIn_test.moc"
