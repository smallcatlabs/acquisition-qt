// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// OAuthManager's state machine as a table (F77: the login's state is
// OAuthManager's alone): a row is a transition, with what the login window,
// which reads that state, says after it. The manager and the window are on a
// bench (loginbench.h), over a network whose replies a row completes by hand,
// in any order. What a session and the rest of the application do with a
// login is in the scenario files (tests/scenarios).

#include <QTest>

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimeZone>

#include "datastore/sqlitedatastore.h"
#include "fakenetworkmanager.h"
#include "loginbench.h"
#include "oauthtestaccess.h"
#include "testsuite.h"
#include "util/oauthmanager.h"
#include "util/oauthtoken.h"

class OAuthManagerTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void transitions_data();
    void transitions();
    void classify_data();
    void classify();
    void storedLoginIsWritten();
    void storedLoginIsRead();
};

namespace {

    QByteArray token(const QString &account, int expires_in)
    {
        return QJsonDocument(
                   QJsonObject{{"access_token", "access-" + account},
                               {"expires_in", expires_in},
                               {"token_type", "bearer"},
                               {"scope", "account:leagues account:stashes account:characters"},
                               {"username", account},
                               {"refresh_token", "refresh-" + account}})
            .toJson(QJsonDocument::Compact);
    }

} // namespace

// A reply Qt has abandoned is closed, and reading it is a warning of Qt's:
// no row may bring one.
void OAuthManagerTest::init()
{
    QTest::failOnWarning();
}

// The login's transitions (oauthmanager.cpp has the diagram, F77 the rule): a
// row is a state, an event, the state after it, what the event did, and what
// the login window says then. The state is reached by `path`, whose steps
// are rows of their own. loginbench.h has the events, the names in `says`,
// and the rules every event of every row is held to besides.
//
// A is the account of the login an earlier run stored (`start stored`), or
// of the first login taken; A2 and A3 are its tokens after a refresh; B is
// another account. Every league list is answered as it is asked, so Login
// is on exactly when the login is Active (tst_logindialog has the lists).
void OAuthManagerTest::transitions_data()
{
    QTest::addColumn<QStringList>("path");
    QTest::addColumn<QString>("from");
    QTest::addColumn<QString>("event");
    QTest::addColumn<QString>("to");
    QTest::addColumn<QString>("does");
    QTest::addColumn<QString>("says");

    using Path = QStringList;
    const auto row = [](const char *name,
                        const Path &path,
                        const char *from,
                        const char *event,
                        const char *to,
                        const char *does,
                        const char *says) {
        QTest::newRow(name) << path << QString(from) << QString(event) << QString(to)
                            << QString(does) << QString(says);
    };

    // The states the rows start from, and the path to each.
    const Path none{"start"};                           // NoLogin / NoBrowser
    const Path stored{"start stored"};                  // Renewing / NoBrowser / A
    const Path active = stored + Path{"grant 0 A2"};    // Active / NoBrowser / A
    const Path renewing = active + Path{"timer"};       // Renewing / NoBrowser / A
    const Path retrying = renewing + Path{"fail 1"};    // Retrying+1 / NoBrowser / A
    const Path ended = renewing + Path{"refuse 1"};     // Ended / NoBrowser
    const Path waiting = none + Path{"authenticate"};   // NoLogin / Waiting
    const Path exchanging = waiting + Path{"redirect"}; // NoLogin / Exchanging
    // With a login held, the user signs in again, as someone else.
    const Path again = active + Path{"authenticate"};       // Active / Waiting / A
    const Path again_exchanging = again + Path{"redirect"}; // Active / Exchanging / A

    // clang-format off
    // --- The login the session uses ---
    row("no login is stored", {}, "",
        "start", "NoLogin / NoBrowser",
        "leagues pc", "Authenticate | nobody | Login off");
    row("NoLogin --a stored token at start--> Renewing", {}, "",
        "start stored", "Renewing / NoBrowser / A",
        "refresh A; leagues pc", "Re-authenticate | as A | Login off");
    row("Renewing --granted--> Active", stored, "Renewing / NoBrowser / A",
        "grant 0 A2", "Active / NoBrowser / A / due 35700",
        "granted A2; stores A2", "Re-authenticate | as A | Login on");
    row("Renewing --refused--> Ended, the token removed (N46, #402)", stored, "Renewing / NoBrowser / A",
        "refuse 0", "Ended / NoBrowser",
        "removes the token", "Authenticate | nobody | Login off | ! <ended>");
    row("Renewing --refused with another error--> Ended", stored, "Renewing / NoBrowser / A",
        "refuse 0 invalid_request", "Ended / NoBrowser",
        "removes the token", "Authenticate | nobody | Login off | ! <ended>");
    row("Renewing --no answer--> Retrying, the token kept (#402)", stored, "Renewing / NoBrowser / A",
        "fail 0", "Retrying+1 / NoBrowser / A / due 30",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("Renewing --a 503 with a page--> Retrying", stored, "Renewing / NoBrowser / A",
        "answer 0 503 page", "Retrying+1 / NoBrowser / A / due 30",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("Renewing --its transfer timeout--> Retrying", stored, "Renewing / NoBrowser / A",
        "timeout 0", "Retrying+1 / NoBrowser / A / due 30",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("Renewing --granted without a refresh token--> Active, with the one held (RFC 6749, 6)",
        stored, "Renewing / NoBrowser / A",
        "grant 0 A2 bare", "Active / NoBrowser / A / due 35700",
        "granted A2; stores access A2, refresh A", "Re-authenticate | as A | Login on");
    row("the refresh token kept is the one the next refresh sends",
        stored + Path{"grant 0 A2 bare"}, "Active / NoBrowser / A / due 35700",
        "timer", "Renewing / NoBrowser / A",
        "refresh A", "Re-authenticate | as A | Login off");
    row("Active --the refresh timer--> Renewing; Login waits and nothing is said (#577)",
        active, "Active / NoBrowser / A / due 35700",
        "timer", "Renewing / NoBrowser / A",
        "refresh A2", "Re-authenticate | as A | Login off");
    row("Renewing --the refresh timer--> nothing: one refresh at a time", renewing, "Renewing / NoBrowser / A",
        "timer", "Renewing / NoBrowser / A",
        "", "Re-authenticate | as A | Login off");
    row("Renewing --granted, later in the run--> Active", renewing, "Renewing / NoBrowser / A",
        "grant 1 A3", "Active / NoBrowser / A / due 35700",
        "granted A3; stores A3", "Re-authenticate | as A | Login on");
    row("Renewing --refused, later in the run--> Ended (#500)", renewing, "Renewing / NoBrowser / A",
        "refuse 1", "Ended / NoBrowser",
        "removes the token", "Authenticate | nobody | Login off | ! <ended>");
    row("a login that ended is not there at the next start", stored + Path{"refuse 0"}, "Ended / NoBrowser",
        "restart", "NoLogin / NoBrowser",
        "leagues pc", "Authenticate | nobody | Login off");
    row("a login whose refresh got no answer is, and is refreshed", stored + Path{"fail 0"},
        "Retrying+1 / NoBrowser / A / due 30",
        "restart", "Renewing / NoBrowser / A",
        "refresh A; leagues pc", "Re-authenticate | as A | Login off");
    row("the login a browser login gave is read at the next start", exchanging + Path{"grant 0 A"},
        "Active / NoBrowser / A / due 35700",
        "restart", "Renewing / NoBrowser / A",
        "refresh A; leagues pc", "Re-authenticate | as A | Login off");
    row("Ended --the refresh timer--> nothing", ended, "Ended / NoBrowser",
        "timer", "Ended / NoBrowser",
        "", "Authenticate | nobody | Login off | ! <ended>");
    row("Ended --a 401--> nothing", ended, "Ended / NoBrowser",
        "reject A2", "Ended / NoBrowser",
        "", "Authenticate | nobody | Login off | ! <ended>");
    row("Renewing --no answer, later in the run--> Retrying", renewing, "Renewing / NoBrowser / A",
        "fail 1", "Retrying+1 / NoBrowser / A / due 30",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("Renewing --a 500--> Retrying", renewing, "Renewing / NoBrowser / A",
        "answer 1 500", "Retrying+1 / NoBrowser / A / due 30",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("Renewing --a 429--> Retrying, for as long as it is asked", renewing, "Renewing / NoBrowser / A",
        "answer 1 429 90", "Retrying+1 / NoBrowser / A / due 90",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("Retrying --the refresh timer--> Renewing", retrying, "Retrying+1 / NoBrowser / A / due 30",
        "timer", "Renewing+1 / NoBrowser / A",
        "refresh A2", "Re-authenticate | as A | Login off");
    row("tried again later the second time",
        retrying + Path{"timer"}, "Renewing+1 / NoBrowser / A",
        "fail 2", "Retrying+2 / NoBrowser / A / due 60",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("and later the third",
        retrying + Path{"timer", "fail 2", "timer"}, "Renewing+2 / NoBrowser / A",
        "fail 3", "Retrying+3 / NoBrowser / A / due 120",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("up to a cap",
        retrying + Path{"timer", "fail 2", "timer", "fail 3", "timer"}, "Renewing+3 / NoBrowser / A",
        "fail 4", "Retrying+4 / NoBrowser / A / due 120",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("a retry that is granted holds the new token, and the error goes",
        retrying + Path{"timer"}, "Renewing+1 / NoBrowser / A",
        "grant 2 A3", "Active / NoBrowser / A / due 35700",
        "granted A3; stores A3", "Re-authenticate | as A | Login on");
    row("Retrying --a 401--> nothing: it waits for the timer", retrying, "Retrying+1 / NoBrowser / A / due 30",
        "reject A2", "Retrying+1 / NoBrowser / A / due 30",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("Active --a 401 for its token--> Renewing (#500)", active, "Active / NoBrowser / A / due 35700",
        "reject A2", "Renewing / NoBrowser / A",
        "refresh A2", "Re-authenticate | as A | Login off");
    row("a 401's renewal that is granted",
        active + Path{"reject A2"}, "Renewing / NoBrowser / A",
        "grant 1 A3", "Active / NoBrowser / A / due 35700",
        "granted A3; stores A3", "Re-authenticate | as A | Login on");
    row("a 401's renewal that is refused ends the login",
        active + Path{"reject A2"}, "Renewing / NoBrowser / A",
        "refuse 1", "Ended / NoBrowser",
        "removes the token", "Authenticate | nobody | Login off | ! <ended>");
    row("Active --a 401 for an earlier token--> nothing",
        renewing + Path{"grant 1 A3"}, "Active / NoBrowser / A / due 35700",
        "reject A2", "Active / NoBrowser / A / due 35700",
        "", "Re-authenticate | as A | Login on");
    row("Renewing --a 401--> nothing: it waits for the renewal", renewing, "Renewing / NoBrowser / A",
        "reject A2", "Renewing / NoBrowser / A",
        "", "Re-authenticate | as A | Login off");
    row("NoLogin --the refresh timer--> nothing", none, "NoLogin / NoBrowser",
        "timer", "NoLogin / NoBrowser",
        "", "Authenticate | nobody | Login off");
    row("NoLogin --a 401--> nothing", none, "NoLogin / NoBrowser",
        "reject A", "NoLogin / NoBrowser",
        "", "Authenticate | nobody | Login off");

    // --- The login in the browser ---
    row("NoBrowser --Authenticate--> Waiting", none, "NoLogin / NoBrowser",
        "authenticate", "NoLogin / Waiting",
        "opens the browser", "Authenticating... | nobody | Login off");
    row("Waiting --redirect with its state and a code--> Exchanging", waiting, "NoLogin / Waiting",
        "redirect", "NoLogin / Exchanging",
        "exchange", "Authenticating... | nobody | Login off");
    row("Exchanging --granted--> NoBrowser, and the login is Active", exchanging, "NoLogin / Exchanging",
        "grant 0 A", "Active / NoBrowser / A / due 35700",
        "granted A; stores A", "Re-authenticate | as A | Login on");
    row("a token that lives no longer than the lead time is refreshed at half its life",
        exchanging, "NoLogin / Exchanging",
        "grant 0 A 300", "Active / NoBrowser / A / due 150",
        "granted A; stores A", "Re-authenticate | as A | Login on");
    row("a token that names no lifetime is held with no refresh due: a 401 is what renews it",
        exchanging, "NoLogin / Exchanging",
        "grant 0 A 0", "Active / NoBrowser / A",
        "granted A; stores A", "Re-authenticate | as A | Login on");
    row("Waiting --redirect with another state--> NoBrowser (#401)", waiting, "NoLogin / Waiting",
        "redirect wrong", "NoLogin / NoBrowser",
        "failed", "Authenticate | nobody | Login off | ! <mismatch>");
    row("Waiting --redirect with an error--> NoBrowser, and the server's words are shown",
        waiting, "NoLogin / Waiting",
        "redirect denied", "NoLogin / NoBrowser",
        "failed",
        "Authenticate | nobody | Login off | ! Authentication failed: access_denied (The user denied the request)");
    row("an error with another state is nobody's word: the mismatch is said", waiting, "NoLogin / Waiting",
        "redirect denied wrong", "NoLogin / NoBrowser",
        "failed", "Authenticate | nobody | Login off | ! <mismatch>");
    row("Waiting --redirect with no code--> NoBrowser", waiting, "NoLogin / Waiting",
        "redirect bare", "NoLogin / NoBrowser",
        "failed", "Authenticate | nobody | Login off | ! <no token>");
    row("tokens in a redirect are not taken", waiting, "NoLogin / Waiting",
        "redirect tokens", "NoLogin / NoBrowser",
        "failed", "Authenticate | nobody | Login off | ! <no token>");
    row("Waiting --Authenticate--> Waiting, as another attempt (#401)", waiting, "NoLogin / Waiting",
        "authenticate", "NoLogin / Waiting",
        "opens the browser", "Authenticating... | nobody | Login off");
    row("the redirect of the attempt before is refused like any wrong state",
        waiting + Path{"authenticate"}, "NoLogin / Waiting",
        "redirect stale", "NoLogin / NoBrowser",
        "failed", "Authenticate | nobody | Login off | ! <mismatch>");
    row("NoBrowser --a redirect--> nothing: the attempt was over", waiting + Path{"redirect wrong"},
        "NoLogin / NoBrowser",
        "redirect", "NoLogin / NoBrowser",
        "", "Authenticate | nobody | Login off | ! <mismatch>");
    row("Authenticate after a failed attempt starts afresh, and its error goes",
        waiting + Path{"redirect wrong"}, "NoLogin / NoBrowser",
        "authenticate", "NoLogin / Waiting",
        "opens the browser", "Authenticating... | nobody | Login off");
    row("Waiting --the refresh timer--> nothing", waiting, "NoLogin / Waiting",
        "timer", "NoLogin / Waiting",
        "", "Authenticating... | nobody | Login off");
    row("Exchanging --refused--> NoBrowser, and the server's words are shown (#401)",
        exchanging, "NoLogin / Exchanging",
        "refuse 0", "NoLogin / NoBrowser",
        "failed", "Authenticate | nobody | Login off | ! Authentication failed: invalid_grant (Invented words)");
    row("Exchanging --a 503 with a page--> NoBrowser", exchanging, "NoLogin / Exchanging",
        "answer 0 503 page", "NoLogin / NoBrowser",
        "failed", "Authenticate | nobody | Login off | ! <no token>");
    row("Exchanging --its transfer timeout--> NoBrowser", exchanging, "NoLogin / Exchanging",
        "timeout 0", "NoLogin / NoBrowser",
        "failed", "Authenticate | nobody | Login off | ! <no token>");
    row("Exchanging --the redirect sent again--> nothing: not exchanged twice",
        exchanging, "NoLogin / Exchanging",
        "redirect again", "NoLogin / Exchanging",
        "", "Authenticating... | nobody | Login off");
    row("Exchanging --Authenticate--> Waiting, the exchange dropped", exchanging, "NoLogin / Exchanging",
        "authenticate", "NoLogin / Waiting",
        "drops the exchange; opens the browser", "Authenticating... | nobody | Login off");
    row("the second attempt's exchange logs in",
        exchanging + Path{"authenticate", "redirect"}, "NoLogin / Exchanging",
        "grant 1 A", "Active / NoBrowser / A / due 35700",
        "granted A; stores A", "Re-authenticate | as A | Login on");

    // --- Both at once ---
    row("Authenticate while the stored login is refreshed", stored, "Renewing / NoBrowser / A",
        "authenticate", "Renewing / Waiting / A",
        "opens the browser", "Authenticating... | as A | Login off");
    row("#410 the stored login is refreshed while the browser is out: any grant answers Authenticate",
        stored + Path{"authenticate"}, "Renewing / Waiting / A",
        "grant 0 A2", "Active / Waiting / A / due 35700",
        "granted A2; stores A2", "Re-authenticate | as A | Login on");
    row("and the browser login goes on: its redirect is taken",
        stored + Path{"authenticate", "grant 0 A2"}, "Active / Waiting / A / due 35700",
        "redirect", "Active / Exchanging / A / due 35700",
        "exchange", "Re-authenticate | as A | Login on");
    row("any --a code exchange granted--> Active, as the account signed in",
        stored + Path{"authenticate", "grant 0 A2", "redirect"}, "Active / Exchanging / A / due 35700",
        "grant 1 B", "Active / NoBrowser / B / due 35700",
        "granted B; stores B", "Re-authenticate | as B | Login on");
    row("the stored login is refused while the browser is out: the browser login is not what failed",
        stored + Path{"authenticate"}, "Renewing / Waiting / A",
        "refuse 0", "Ended / Waiting",
        "removes the token", "Authenticating... | nobody | Login off | ! <ended>");
    row("Ended --a code exchange granted--> Active: only a new login replaces one that ended",
        stored + Path{"authenticate", "refuse 0", "redirect"}, "Ended / Exchanging",
        "grant 1 B", "Active / NoBrowser / B / due 35700",
        "granted B; stores B", "Re-authenticate | as B | Login on");
    row("Authenticate once the login has ended", ended, "Ended / NoBrowser",
        "authenticate", "Ended / Waiting",
        "opens the browser", "Authenticating... | nobody | Login off | ! <ended>");
    row("a redirect while the stored login is refreshed is taken",
        stored + Path{"authenticate"}, "Renewing / Waiting / A",
        "redirect", "Renewing / Exchanging / A",
        "exchange", "Authenticating... | as A | Login off");
    row("Renewing --a code exchange granted--> Active, the refresh on its way dropped",
        stored + Path{"authenticate", "redirect"}, "Renewing / Exchanging / A",
        "grant 1 B", "Active / NoBrowser / B / due 35700",
        "granted B; drops the refresh; stores B", "Re-authenticate | as B | Login on");
    row("the next refresh is the new login's",
        stored + Path{"authenticate", "redirect", "grant 1 B"}, "Active / NoBrowser / B / due 35700",
        "timer", "Renewing / NoBrowser / B",
        "refresh B", "Re-authenticate | as B | Login off");
    row("Authenticate with a login held", active, "Active / NoBrowser / A / due 35700",
        "authenticate", "Active / Waiting / A / due 35700",
        "opens the browser", "Authenticating... | as A | Login on");
    row("a failed attempt keeps the login held", again, "Active / Waiting / A / due 35700",
        "redirect wrong", "Active / NoBrowser / A / due 35700",
        "failed", "Re-authenticate | as A | Login on | ! <mismatch>");
    row("a refresh while the browser is out", again, "Active / Waiting / A / due 35700",
        "timer", "Renewing / Waiting / A",
        "refresh A2", "Authenticating... | as A | Login off");
    row("#410 a refresh refused while the browser is out ends the login, not the browser login",
        again + Path{"timer"}, "Renewing / Waiting / A",
        "refuse 1", "Ended / Waiting",
        "removes the token", "Authenticating... | nobody | Login off | ! <ended>");
    row("#410 a redirect during a refresh is taken",
        again + Path{"timer"}, "Renewing / Waiting / A",
        "redirect", "Renewing / Exchanging / A",
        "exchange", "Authenticating... | as A | Login off");
    row("and its exchange, granted, drops the refresh",
        again + Path{"timer", "redirect"}, "Renewing / Exchanging / A",
        "grant 2 B", "Active / NoBrowser / B / due 35700",
        "granted B; drops the refresh; stores B", "Re-authenticate | as B | Login on");
    row("a refused exchange keeps the login held, and its token",
        again_exchanging, "Active / Exchanging / A / due 35700",
        "refuse 1", "Active / NoBrowser / A / due 35700",
        "failed", "Re-authenticate | as A | Login on | ! Authentication failed: invalid_grant (Invented words)");
    row("a refresh during the exchange", again_exchanging, "Active / Exchanging / A / due 35700",
        "timer", "Renewing / Exchanging / A",
        "refresh A2", "Authenticating... | as A | Login off");
    row("is taken when it is granted, and the exchange goes on",
        again_exchanging + Path{"timer"}, "Renewing / Exchanging / A",
        "grant 2 A3", "Active / Exchanging / A / due 35700",
        "granted A3; stores A3", "Re-authenticate | as A | Login on");
    row("the redirect sent again after that refresh is still not exchanged",
        again_exchanging + Path{"timer", "grant 2 A3"}, "Active / Exchanging / A / due 35700",
        "redirect again", "Active / Exchanging / A / due 35700",
        "", "Re-authenticate | as A | Login on");
    row("the exchange's answer is the login held, though a refresh was answered meanwhile",
        again_exchanging + Path{"timer", "grant 2 A3"}, "Active / Exchanging / A / due 35700",
        "grant 1 B", "Active / NoBrowser / B / due 35700",
        "granted B; stores B", "Re-authenticate | as B | Login on");
    row("and the next refresh sends its refresh token",
        again_exchanging + Path{"timer", "grant 2 A3", "grant 1 B"}, "Active / NoBrowser / B / due 35700",
        "timer", "Renewing / NoBrowser / B",
        "refresh B", "Re-authenticate | as B | Login off");

    // --- Login, which the window offers only for an Active login (#577) ---
    row("Login asks for a session as the account held, and the window saves it",
        active, "Active / NoBrowser / A / due 35700",
        "login", "Active / NoBrowser / A / due 35700",
        "session A, pc, Hardcore; saves account=A", "Re-authenticate | as A | Login off \"Logging in...\"");
    row("#408 any --a session is started--> NoBrowser: the waiting browser login is ended",
        again, "Active / Waiting / A / due 35700",
        "login", "Active / NoBrowser / A / due 35700",
        "session A, pc, Hardcore; saves account=A", "Authenticating... | as A | Login off \"Logging in...\"");
    row("the redirect that comes after it is nobody's: nothing is exchanged", again + Path{"login"},
        "Active / NoBrowser / A / due 35700",
        "redirect", "Active / NoBrowser / A / due 35700",
        "", "Authenticating... | as A | Login off \"Logging in...\"");
    row("#414 a session started during the exchange drops it",
        again_exchanging, "Active / Exchanging / A / due 35700",
        "login", "Active / NoBrowser / A / due 35700",
        "drops the exchange; session A, pc, Hardcore; saves account=A",
        "Authenticating... | as A | Login off \"Logging in...\"");
    row("and the login held is still refreshed on time, with its own refresh token",
        again_exchanging + Path{"login"}, "Active / NoBrowser / A / due 35700",
        "timer", "Renewing / NoBrowser / A",
        "refresh A2", "Authenticating... | as A | Login off \"Logging in...\"");
    row("#295 a Login that is refused ends nothing: the browser login goes on waiting",
        again, "Active / Waiting / A / due 35700",
        "login refused", "Active / Waiting / A / due 35700",
        "session A, pc, Hardcore, refused",
        "Authenticating... | as A | Login on | ! The bench cannot start this session.");
    row("a refusal is about its account: a refresh of the same account's login leaves it shown",
        again + Path{"login refused", "timer"}, "Renewing / Waiting / A",
        "grant 1 A3", "Active / Waiting / A / due 35700",
        "granted A3; stores A3",
        "Re-authenticate | as A | Login on | ! The bench cannot start this session.");
    row("and it goes when another account's login is taken",
        again + Path{"login refused", "redirect"}, "Active / Exchanging / A / due 35700",
        "grant 1 B", "Active / NoBrowser / B / due 35700",
        "granted B; stores B", "Re-authenticate | as B | Login on");
    row("Login for the account that signed in meanwhile",
        again + Path{"login refused", "redirect", "grant 1 B"}, "Active / NoBrowser / B / due 35700",
        "login", "Active / NoBrowser / B / due 35700",
        "session B, pc, Hardcore; saves account=B", "Re-authenticate | as B | Login off \"Logging in...\"");
    row("Login without a league asks for no session, and ends nothing",
        again + Path{"league none"}, "Active / Waiting / A / due 35700",
        "login", "Active / Waiting / A / due 35700",
        "", "Authenticating... | as A | Login on | ! <no league>");
    row("a press with no login says so", none, "NoLogin / NoBrowser",
        "press login", "NoLogin / NoBrowser",
        "", "Authenticate | nobody | Login off | ! You are not authenticated.");
    row("a press while the login is renewed logs nobody in, and says nothing", renewing, "Renewing / NoBrowser / A",
        "press login", "Renewing / NoBrowser / A",
        "", "Re-authenticate | as A | Login off");
    row("a press while the renewal is retried adds nothing to what the state says",
        retrying, "Retrying+1 / NoBrowser / A / due 30",
        "press login", "Retrying+1 / NoBrowser / A / due 30",
        "", "Re-authenticate | as A | Login off | ! <retrying>");
    row("a press once the login has ended adds nothing either", ended, "Ended / NoBrowser",
        "press login", "Ended / NoBrowser",
        "", "Authenticate | nobody | Login off | ! <ended>");
    row("#577 Login with an access token that expired while the computer slept, the refresh timer overdue: "
        "it logs in, and the timer renews the login as soon as it fires",
        exchanging + Path{"grant 0 A 2", "asleep 2100"}, "Active / NoBrowser / A / due 0",
        "login", "Renewing / NoBrowser / A",
        "refresh A; session A, pc, Hardcore; saves account=A",
        "Re-authenticate | as A | Login off \"Logging in...\"");
    // clang-format on
}

void OAuthManagerTest::transitions()
{
    QFETCH(QStringList, path);
    QFETCH(QString, from);
    QFETCH(QString, event);
    QFETCH(QString, to);
    QFETCH(QString, does);
    QFETCH(QString, says);

    LoginBench bench;
    QCOMPARE(bench.event("leagues at once"), QString());
    for (const QString &step : path) {
        const QString problem = bench.event(step);
        QVERIFY2(problem.isEmpty(),
                 qPrintable(QString("on the way, at '%1': %2").arg(step, problem)));
    }
    if (!path.isEmpty()) {
        QCOMPARE(bench.state(), from);
    }
    const QString problem = bench.event(event);
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    // All three, so that a row that is wrong is read once.
    const QString expected = QString("\n  to:   %1\n  does: %2\n  says: %3").arg(to, does, says);
    const QString found = QString("\n  to:   %1\n  does: %2\n  says: %3")
                              .arg(bench.state(), bench.does(), bench.says());
    QVERIFY2(found == expected, qPrintable("found" + found + "\nexpected" + expected));
}

// What an answer of the token endpoint comes to (OAuthManager::classify):
// only a 4xx other than 429 that names an error refuses the grant; any other
// failure is passing, and is tried again no sooner than Retry-After asks.
void OAuthManagerTest::classify_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<int>("retry_after"); // -1 for none
    QTest::addColumn<QString>("verdict");

    const QByteArray granted = token("A", 36000);
    // clang-format off
    QTest::newRow("200 with a token") << 200 << granted << -1 << "granted";
    QTest::newRow("200 malformed") << 200 << QByteArray("{\"access_token\":") << -1 << "retry";
    QTest::newRow("200 without a token") << 200 << QByteArray("{}") << -1 << "retry";
    QTest::newRow("400 invalid_grant") << 400 << QByteArray(R"({"error":"invalid_grant"})") << -1 << "refused";
    QTest::newRow("400 another error") << 400 << QByteArray(R"({"error":"invalid_request"})") << -1 << "refused";
    QTest::newRow("400 an error that is not a string") << 400 << QByteArray(R"({"error":{"code":1}})") << -1 << "retry";
    QTest::newRow("401 invalid_client") << 401 << QByteArray(R"({"error":"invalid_client"})") << -1 << "refused";
    QTest::newRow("429 with Retry-After") << 429 << QByteArray(R"({"error":"rate_limited"})") << 90 << "retry after 90";
    QTest::newRow("429 without Retry-After") << 429 << QByteArray() << -1 << "retry";
    QTest::newRow("500 naming an error") << 500 << QByteArray(R"({"error":"server_error"})") << -1 << "retry";
    QTest::newRow("503 temporarily_unavailable") << 503 << QByteArray(R"({"error":"temporarily_unavailable"})") << 30 << "retry after 30";
    QTest::newRow("503 from the CDN, in HTML") << 503 << QByteArray("<html>Service Unavailable</html>") << -1 << "retry";
    QTest::newRow("no answer") << 0 << QByteArray() << -1 << "retry";
    // clang-format on
}

void OAuthManagerTest::classify()
{
    QFETCH(int, status);
    QFETCH(QByteArray, body);
    QFETCH(int, retry_after);
    QFETCH(QString, verdict);
    QCOMPARE(OAuthTestAccess::classify(status,
                                       body,
                                       retry_after < 0 ? std::nullopt
                                                       : std::optional<int>(retry_after)),
             verdict);
}

// The login in the global store is read by later versions and by earlier ones,
// and one that does not read is lost. These two tests hold its JSON: the
// keys, the value types and the date format.
void OAuthManagerTest::storedLoginIsWritten()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeNetworkManager network;
    SqliteDataStore datastore(dir.filePath("global.db"));
    datastore.Set(DataStore::ReplaceOnly::OAuthToken, R"({"refresh_token":"made-up-old"})");
    const OAuthManager manager(network, datastore);
    QCOMPARE(network.count(), 1);
    network.sent(0).reply->finish({{"Content-Type", "application/json"}},
                                  200,
                                  QNetworkReply::NoError,
                                  R"({"access_token":"made-up/access+\"é\"","expires_in":36000,)"
                                  R"("token_type":"bearer","scope":"account:stashes",)"
                                  R"("username":"Tester#1234","sub":"made-up-sub",)"
                                  R"("refresh_token":"made-up/refresh+\\="})");

    const QString stored = datastore.Get(DataStore::ReplaceOnly::OAuthToken);
    const QString birthday
        = QJsonDocument::fromJson(stored.toUtf8()).object().value("birthday").toString();
    const QDateTime received = QDateTime::fromString(birthday, Qt::RFC2822Date).toLocalTime();
    QVERIFY2(received.isValid(), qPrintable(stored));
    QCOMPARE(stored,
             QString(R"({"access_token":"made-up/access+\"é\"","expires_in":36000,)"
                     R"("refresh_token":"made-up/refresh+\\=","scope":"account:stashes",)"
                     R"("username":"Tester#1234","sub":"made-up-sub","token_type":"bearer",)"
                     R"("birthday":"%1","access_expiration":"%2","refresh_expiration":"%3"})")
                 .arg(birthday,
                      received.addSecs(36000).toString(Qt::RFC2822Date),
                      received.addDays(7).toString(Qt::RFC2822Date)));
}

void OAuthManagerTest::storedLoginIsRead()
{
    const OAuthToken token = OAuthToken::fromJson(
        R"({"access_token":"made-up/access+\"é\"","expires_in":36000,)"
        R"("refresh_token":"made-up/refresh+\\=","scope":"account:stashes",)"
        R"("username":"Tester#1234","sub":"made-up-sub","token_type":"bearer",)"
        R"("birthday":"01 Dec 2026 10:00:00 +0100",)"
        R"("access_expiration":"01 Dec 2026 20:00:00 +0100",)"
        R"("refresh_expiration":"08 Dec 2026 10:00:00 +0100"})");

    QCOMPARE(token.access_token.reveal(), QString(R"(made-up/access+"é")"));
    QCOMPARE(token.expires_in, 36000);
    QCOMPARE(token.refresh_token.reveal(), QString(R"(made-up/refresh+\=)"));
    QCOMPARE(token.scope, QString("account:stashes"));
    QCOMPARE(token.username, QString("Tester#1234"));
    QCOMPARE(token.sub, QString("made-up-sub"));
    QCOMPARE(token.token_type, QString("bearer"));
    const QDateTime received(QDate(2026, 12, 1), QTime(9, 0), QTimeZone::UTC);
    QCOMPARE(token.birthday, received);
    QCOMPARE(token.access_expiration, received.addSecs(36000));
    QCOMPARE(token.refresh_expiration, received.addDays(7));
}

ACQ_TEST_MAIN(OAuthManagerTest)
#include "tst_oauthmanager.moc"
