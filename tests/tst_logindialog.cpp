// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The login window's two league lists as a table (logindialog.cpp has the
// diagram of their states): the list of a realm that has one, asked for
// without the login's token, and the leagues of the account's Path of Exile 2
// characters, asked for with it. A row is where the window is, an event,
// what the event did, what the window says then, and what its league box
// shows. The window and the login are on a bench (loginbench.h), over a
// network whose replies a row completes by hand.
//
// The login's own transitions are tst_oauthmanager's table. What a session
// does with the league chosen is in the scenario files (tests/scenarios).

#include <QTest>

#include "loginbench.h"
#include "testsuite.h"
#include "ui/logindialog.h"

class LoginDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void leagueLists_data();
    void leagueLists();
    void theLoginWindowIsAnOrdinaryWindowOnMacOS();
};

void LoginDialogTest::init()
{
    LoginBench::failOnWarnings();
}

// A is the account of the stored login, A2 its token once refreshed, B
// another account that signs in with the browser. Requests are counted from
// 0 for each kind: `leagues 1 fail` is the second league list asked for.
//
// The league box is written as `realm: league of the leagues listed`, with
// `off` when no league can be chosen, the placeholder in quotes when no
// league is shown, `typed` when a league can be typed (a private league, in
// the realms with a league list), and `+note` when the note about Path of
// Exile 2 is shown.
void LoginDialogTest::leagueLists_data()
{
    QTest::addColumn<QStringList>("path");
    QTest::addColumn<QString>("event");
    QTest::addColumn<QString>("does");
    QTest::addColumn<QString>("says");
    QTest::addColumn<QString>("leagues");

    using Path = QStringList;
    const auto row = [](const char *name,
                        const Path &path,
                        const char *event,
                        const char *does,
                        const char *says,
                        const char *leagues) {
        QTest::newRow(name) << path << QString(event) << QString(does) << QString(says)
                            << QString(leagues);
    };

    // Where the rows start from, and the path to each.
    // Signed in as A, with the list of `pc`: the league saved is chosen.
    const Path pc{"start stored", "grant 0 A2", "leagues 0 ok"};
    // The same with no league saved, and with a league no list has.
    const Path first_run{"setting league", "start stored", "grant 0 A2"};
    const Path private_league{"setting league Invented League (PL12345)",
                              "start stored",
                              "grant 0 A2"};
    // `xbox` chosen, its list on its way.
    const Path xbox = pc + Path{"realm xbox"};
    // Nobody signed in, and the list of `pc` held no league.
    const Path nobody_empty{"start", "leagues 0 empty"};
    // Started on `poe2`: the stored login refused, and signed in.
    const Path poe2_ended{"setting realm poe2", "start stored", "refuse 0"};
    const Path poe2_start{"setting realm poe2", "start stored", "grant 0 A2"};
    // `poe2` chosen after `pc`, the characters asked for.
    const Path poe2 = pc + Path{"realm poe2"};
    // Another account signs in.
    const Path as_b{"authenticate", "redirect"};

    // clang-format off
    // --- A realm with a league list ---
    row("the saved realm's list is asked for at start, without a login", {},
        "start",
        "leagues pc", "Authenticate | nobody | Login off", "pc: off");
    row("Asking --a list--> Have: the saved league is chosen", {"start"},
        "leagues 0 ok",
        "", "Authenticate | nobody | Login off", "pc: Hardcore of Standard, Hardcore typed");
    row("Login waits for the list, though the login is Active", {"start stored"},
        "grant 0 A2",
        "granted A2; stores A2", "Re-authenticate | as A | Login off", "pc: off");
    row("and is offered once it is in", {"start stored", "grant 0 A2"},
        "leagues 0 ok",
        "", "Re-authenticate | as A | Login on", "pc: Hardcore of Standard, Hardcore typed");
    row("Have --another realm--> Asking: its list is asked for, and Login waits (#287)", pc,
        "realm xbox",
        "leagues xbox", "Re-authenticate | as A | Login off", "xbox: off Hardcore of Standard, Hardcore typed");
    row("Asking --another realm--> Asking: the earlier request is dropped without a word", xbox,
        "realm sony",
        "leagues sony; drops the leagues xbox",
        "Re-authenticate | as A | Login off", "sony: off Hardcore of Standard, Hardcore typed");
    row("the list shown is the last realm's, with the saved league if it has it", xbox + Path{"realm sony"},
        "leagues 2 of Standard, Hardcore, Solo Self-Found",
        "", "Re-authenticate | as A | Login on",
        "sony: Hardcore of Standard, Hardcore, Solo Self-Found typed");
    row("Asking --the same realm--> nothing: one choice, one request", xbox,
        "realm xbox",
        "", "Re-authenticate | as A | Login off", "xbox: off Hardcore of Standard, Hardcore typed");
    row("Have --the same realm--> nothing", pc,
        "realm pc",
        "", "Re-authenticate | as A | Login on", "pc: Hardcore of Standard, Hardcore typed");
    row("a realm whose list was had before is asked for again", xbox + Path{"leagues 1 ok"},
        "realm pc",
        "leagues pc", "Re-authenticate | as A | Login off", "pc: off Hardcore of Standard, Hardcore typed");
    row("Asking --no answer--> Failed: said, and Login withheld", xbox,
        "leagues 1 fail",
        "", "Re-authenticate | as A | Login off | ! Error requesting leagues: fake network error",
        "xbox: off Hardcore of Standard, Hardcore typed");
    row("Asking --a page--> Failed", xbox,
        "leagues 1 page",
        "", "Re-authenticate | as A | Login off | ! Error requesting leagues: the reply could not be read",
        "xbox: off Hardcore of Standard, Hardcore typed");
    row("Asking --a list of no league--> Failed, with no league saved to fall back on", first_run,
        "leagues 0 empty",
        "", "Re-authenticate | as A | Login off | ! Error requesting leagues: the list held no leagues",
        "pc: off");
    row("Failed --the same realm--> Asking: asked again, and the error stands until the answer",
        xbox + Path{"leagues 1 fail"},
        "realm xbox",
        "leagues xbox", "Re-authenticate | as A | Login off | ! Error requesting leagues: fake network error",
        "xbox: off Hardcore of Standard, Hardcore typed");
    row("and once more asks nothing", xbox + Path{"leagues 1 fail", "realm xbox"},
        "realm xbox",
        "", "Re-authenticate | as A | Login off | ! Error requesting leagues: fake network error",
        "xbox: off Hardcore of Standard, Hardcore typed");
    row("another failure's reason replaces the one shown", xbox + Path{"leagues 1 fail", "realm xbox"},
        "leagues 2 page",
        "", "Re-authenticate | as A | Login off | ! Error requesting leagues: the reply could not be read",
        "xbox: off Hardcore of Standard, Hardcore typed");
    row("Failed --another realm--> Asking: the error stands until its answer too",
        xbox + Path{"leagues 1 page"},
        "realm sony",
        "leagues sony",
        "Re-authenticate | as A | Login off | ! Error requesting leagues: the reply could not be read",
        "sony: off Hardcore of Standard, Hardcore typed");
    row("a list takes the error away, and gives Login back", xbox + Path{"leagues 1 page", "realm sony"},
        "leagues 2 ok",
        "", "Re-authenticate | as A | Login on", "sony: Hardcore of Standard, Hardcore typed");
    row("first run: the realm's first league is shown, and the setting left alone (#480)", first_run,
        "leagues 0 ok",
        "", "Re-authenticate | as A | Login on", "pc: Standard of Standard, Hardcore typed");
    row("the league the user picks is saved", first_run + Path{"leagues 0 ok"},
        "league Hardcore",
        "saves league=Hardcore", "Re-authenticate | as A | Login on",
        "pc: Hardcore of Standard, Hardcore typed");
    row("a saved league no list has is shown, not listed, and stays saved", private_league,
        "leagues 0 ok",
        "", "Re-authenticate | as A | Login on",
        "pc: Invented League (PL12345) of Standard, Hardcore typed");
    row("a failed list leaves it saved", private_league + Path{"leagues 0 ok", "realm xbox"},
        "leagues 1 fail",
        "", "Re-authenticate | as A | Login off | ! Error requesting leagues: fake network error",
        "xbox: off Invented League (PL12345) of Standard, Hardcore typed");
    row("and the next list shows it again",
        private_league + Path{"leagues 0 ok", "realm xbox", "leagues 1 fail", "realm pc"},
        "leagues 2 ok",
        "", "Re-authenticate | as A | Login on",
        "pc: Invented League (PL12345) of Standard, Hardcore typed");
    row("Login logs in to it", private_league + Path{"leagues 0 ok"},
        "login",
        "session A, pc, Invented League (PL12345); saves account=A",
        "Re-authenticate | as A | Login off \"Logging in...\"",
        "pc: Invented League (PL12345) of Standard, Hardcore typed");

    row("the realm chosen is saved when Login is pressed", xbox + Path{"leagues 1 ok"},
        "login",
        "session A, xbox, Hardcore; saves account=A; saves realm=xbox",
        "Re-authenticate | as A | Login off \"Logging in...\"",
        "xbox: Hardcore of Standard, Hardcore typed");

    // --- The two errors at once (#480) ---
    row("Authenticate leaves the list's error shown", nobody_empty,
        "authenticate",
        "opens the browser",
        "Authenticating... | nobody | Login off | ! Error requesting leagues: the list held no leagues",
        "pc: off");
    row("a sign-in error is shown with the list's: Login is still withheld for that",
        nobody_empty + Path{"authenticate"},
        "redirect denied",
        "failed",
        "Authenticate | nobody | Login off | ! Authentication failed: access_denied (The user denied the request)"
        " // Error requesting leagues: the list held no leagues",
        "pc: off");
    row("the list arrives: its error is over, and the sign-in error stays",
        nobody_empty + Path{"authenticate", "redirect denied", "realm pc"},
        "leagues 1 ok",
        "",
        "Authenticate | nobody | Login off | ! Authentication failed: access_denied (The user denied the request)",
        "pc: Hardcore of Standard, Hardcore typed");

    // --- `poe2`: the leagues of the account's characters (#643) ---
    row("NotAsked: with nobody signed in nothing is asked for", {"setting realm poe2"},
        "start",
        "", "Authenticate | nobody | Login off", "poe2: off \"Authenticate to see your leagues\" +note");
    row("nor once the stored login is refused", {"setting realm poe2", "start stored"},
        "refuse 0",
        "removes the token", "Authenticate | nobody | Login off | ! <ended>",
        "poe2: off \"Authenticate to see your leagues\" +note");
    row("nor when `poe2` is chosen again", poe2_ended,
        "realm poe2",
        "", "Authenticate | nobody | Login off | ! <ended>",
        "poe2: off \"Authenticate to see your leagues\" +note");
    row("NotAsked --a login--> Asking: the characters are asked for, with its token",
        poe2_ended + as_b,
        "grant 1 B",
        "granted B; characters as B; stores B", "Re-authenticate | as B | Login off",
        "poe2: off +note");
    row("Asking --the characters--> Have: their leagues, the first chosen, none typed",
        poe2_ended + as_b + Path{"grant 1 B"},
        "characters 0 two",
        "", "Re-authenticate | as B | Login on",
        "poe2: Early Access of Early Access, Conquerors of Wraeclast +note");
    row("a start on `poe2` with a stored login asks once it is refreshed, and for no league list",
        {"setting realm poe2", "start stored"},
        "grant 0 A2",
        "granted A2; characters as A2; stores A2", "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("#737 leaving `poe2` asks for the first league list, without the token already in force",
        poe2_start + Path{"characters 0 two"},
        "realm pc",
        "leagues pc", "Re-authenticate | as A | Login off", "pc: off");
    row("and the realm with a list is as it ever was",
        poe2_start + Path{"characters 0 two", "realm pc"},
        "leagues 0 ok",
        "", "Re-authenticate | as A | Login on", "pc: Hardcore of Standard, Hardcore typed");
    row("Have --`poe2` again--> nothing: the answer is kept, and shown",
        poe2_start + Path{"characters 0 two", "realm pc", "leagues 0 ok"},
        "realm poe2",
        "", "Re-authenticate | as A | Login on",
        "poe2: Early Access of Early Access, Conquerors of Wraeclast +note");
    row("the league picked for `poe2` is remembered apart from the other realms'",
        poe2_start + Path{"characters 0 two"},
        "league Conquerors of Wraeclast",
        "saves league_poe2=Conquerors of Wraeclast", "Re-authenticate | as A | Login on",
        "poe2: Conquerors of Wraeclast of Early Access, Conquerors of Wraeclast +note");
    row("Login asks for a session of `poe2` and the league chosen",
        poe2_start + Path{"characters 0 two", "league Conquerors of Wraeclast"},
        "login",
        "session A, poe2, Conquerors of Wraeclast; saves account=A",
        "Re-authenticate | as A | Login off \"Logging in...\"",
        "poe2: Conquerors of Wraeclast of Early Access, Conquerors of Wraeclast +note");
    row("the league remembered for `poe2` is chosen while a character is in it",
        {"setting realm poe2", "setting league_poe2 Conquerors of Wraeclast", "start stored", "grant 0 A2"},
        "characters 0 two",
        "", "Re-authenticate | as A | Login on",
        "poe2: Conquerors of Wraeclast of Early Access, Conquerors of Wraeclast +note");
    row("and when none is any more, no league is chosen for the user",
        {"setting realm poe2", "setting league_poe2 Conquerors of Wraeclast", "start stored", "grant 0 A2"},
        "characters 0 in Invented League",
        "", "Re-authenticate | as A | Login on", "poe2: \"Choose a league\" of Invented League +note");
    row("Login then asks for a league, and for no session; what is remembered stays",
        {"setting realm poe2", "setting league_poe2 Conquerors of Wraeclast", "start stored", "grant 0 A2",
         "characters 0 in Invented League"},
        "login",
        "", "Re-authenticate | as A | Login on | ! <no league>",
        "poe2: \"Choose a league\" of Invented League +note");
    row("until the user picks one",
        {"setting realm poe2", "setting league_poe2 Conquerors of Wraeclast", "start stored", "grant 0 A2",
         "characters 0 in Invented League", "login"},
        "league Invented League",
        "saves league_poe2=Invented League", "Re-authenticate | as A | Login on | ! <no league>",
        "poe2: Invented League of Invented League +note");

    row("NotAsked --`poe2` chosen, signed in--> Asking", pc,
        "realm poe2",
        "characters as A2", "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("Asking --another realm--> Asking: the request is let finish", poe2,
        "realm pc",
        "leagues pc", "Re-authenticate | as A | Login off", "pc: off");
    row("Asking --`poe2` again--> nothing", poe2 + Path{"realm pc"},
        "realm poe2",
        "drops the leagues pc", "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("the characters answered while another realm is shown change nothing there",
        poe2 + Path{"realm pc", "leagues 1 ok"},
        "characters 0 two",
        "", "Re-authenticate | as A | Login on", "pc: Hardcore of Standard, Hardcore typed");
    row("and are what `poe2` shows when it is chosen",
        poe2 + Path{"realm pc", "leagues 1 ok", "characters 0 two"},
        "realm poe2",
        "", "Re-authenticate | as A | Login on",
        "poe2: Early Access of Early Access, Conquerors of Wraeclast +note");
    row("Have --the login refreshed--> Have: the same account's leagues are not asked for again",
        poe2 + Path{"characters 0 two", "timer"},
        "grant 1 A3",
        "granted A3; stores A3", "Re-authenticate | as A | Login on",
        "poe2: Early Access of Early Access, Conquerors of Wraeclast +note");
    row("Asking --another account's login--> Asking, for its characters: the earlier request is dropped",
        poe2 + as_b,
        "grant 1 B",
        "granted B; characters as B; drops the characters; stores B", "Re-authenticate | as B | Login off",
        "poe2: off +note");
    row("the leagues are those of the account signed in", poe2 + as_b + Path{"grant 1 B"},
        "characters 1 in Invented League",
        "", "Re-authenticate | as B | Login on", "poe2: Invented League of Invented League +note");
    row("Have --the login ends--> NotAsked: whose leagues they were is nobody's now",
        poe2 + Path{"characters 0 two", "timer"},
        "refuse 1",
        "removes the token", "Authenticate | nobody | Login off | ! <ended>",
        "poe2: off \"Authenticate to see your leagues\" +note");

    row("Asking --no character--> NoLeague: said, and Login withheld", poe2,
        "characters 0 none",
        "", "Re-authenticate | as A | Login off | ! <no character>",
        "poe2: off +note");
    row("a character in no league is none", poe2,
        "characters 0 in nothing",
        "", "Re-authenticate | as A | Login off | ! <no character>",
        "poe2: off +note");
    row("NoLeague --`poe2` again--> nothing: it is the account's answer like any other",
        poe2 + Path{"characters 0 none"},
        "realm poe2",
        "", "Re-authenticate | as A | Login off | ! <no character>",
        "poe2: off +note");
    row("it is said only while `poe2` is chosen",
        poe2 + Path{"characters 0 none", "realm pc"},
        "leagues 1 ok",
        "", "Re-authenticate | as A | Login on", "pc: Hardcore of Standard, Hardcore typed");
    row("and again when it is, with nothing asked",
        poe2 + Path{"characters 0 none", "realm pc", "leagues 1 ok"},
        "realm poe2",
        "", "Re-authenticate | as A | Login off | ! <no character>",
        "poe2: off +note");
    row("NoLeague --another account's login--> Asking",
        poe2 + Path{"characters 0 none"} + as_b,
        "grant 1 B",
        "granted B; characters as B; stores B", "Re-authenticate | as B | Login off",
        "poe2: off +note");

    row("Asking --no answer--> Waiting: said, and asked again by the window after a wait within "
        "the server's limits",
        poe2,
        "characters 0 fail",
        "saves the wait; waits 91 s",
        "Re-authenticate | as A | Login off | ! Error requesting leagues: fake network error."
        " Acquisition asks again at <time>.",
        "poe2: off +note");
    row("Asking --a page--> Waiting, the same", poe2,
        "characters 0 page",
        "saves the wait; waits 91 s",
        "Re-authenticate | as A | Login off | ! Error requesting leagues: the reply could not be read."
        " Acquisition asks again at <time>.",
        "poe2: off +note");
    row("Waiting --`poe2` again--> nothing: nothing the user does asks sooner",
        poe2 + Path{"characters 0 fail"},
        "realm poe2",
        "",
        "Re-authenticate | as A | Login off | ! Error requesting leagues: fake network error."
        " Acquisition asks again at <time>.",
        "poe2: off +note");
    row("nor another realm in between",
        poe2 + Path{"characters 0 fail", "realm pc", "leagues 1 ok"},
        "realm poe2",
        "",
        "Re-authenticate | as A | Login off | ! Error requesting leagues: fake network error."
        " Acquisition asks again at <time>.",
        "poe2: off +note");
    row("Waiting --the wait is over--> Asking, and what was said goes", poe2 + Path{"characters 0 fail"},
        "wait over",
        "characters as A2; forgets the wait",
        "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("and the answer takes the error away", poe2 + Path{"characters 0 fail", "wait over"},
        "characters 1 two",
        "", "Re-authenticate | as A | Login on",
        "poe2: Early Access of Early Access, Conquerors of Wraeclast +note");

    row("Asking --a 401--> Waiting, and the login is renewed (#500)", poe2,
        "characters 0 401",
        "refresh A2; saves the wait; waits 91 s",
        "Re-authenticate | as A | Login off | ! Error requesting leagues: fake network error."
        " Acquisition asks again at <time>.",
        "poe2: off +note");
    row("a wait that is over meanwhile leaves the request to the new token",
        poe2 + Path{"characters 0 401"},
        "wait over",
        "forgets the wait",
        "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("which sends it once", poe2 + Path{"characters 0 401", "wait over"},
        "grant 1 A3",
        "granted A3; characters as A3; stores A3",
        "Re-authenticate | as A | Login off",
        "poe2: off +note");

    row("Asking --a 429--> Waiting, for as long as told and the limiter's margin", poe2,
        "characters 0 429 300",
        "saves the wait; waits 361 s",
        "Re-authenticate | as A | Login off | ! <too many> Acquisition asks again at <time>.",
        "poe2: off +note");
    row("a 429 that names no time is waited for as the limiter would", poe2,
        "characters 0 429",
        "saves the wait; waits 961 s",
        "Re-authenticate | as A | Login off | ! <too many> Acquisition asks again at <time>.",
        "poe2: off +note");
    row("of a month, a day is waited for (the bench sees that the day is named)", poe2,
        "characters 0 429 2592000",
        "saves the wait; waits 86461 s",
        "Re-authenticate | as A | Login off | ! <too many> Acquisition asks again at <time>.",
        "poe2: off +note");
    row("Waiting, as told --`poe2` again--> nothing", poe2 + Path{"characters 0 429 300"},
        "realm poe2",
        "",
        "Re-authenticate | as A | Login off | ! <too many> Acquisition asks again at <time>.",
        "poe2: off +note");
    row("Waiting --another account's login--> Waiting: the wait is the server's, for anybody",
        poe2 + Path{"characters 0 429 300"} + as_b,
        "grant 1 B",
        "granted B; stores B",
        "Re-authenticate | as B | Login off | ! <too many> Acquisition asks again at <time>.",
        "poe2: off +note");
    row("Waiting --the wait is over, another realm chosen--> nothing is asked until `poe2` is",
        poe2 + Path{"characters 0 429 300", "realm pc", "leagues 1 ok"},
        "wait over",
        "forgets the wait", "Re-authenticate | as A | Login on", "pc: Hardcore of Standard, Hardcore typed");
    row("then `poe2` asks",
        poe2 + Path{"characters 0 429 300", "realm pc", "leagues 1 ok", "wait over"},
        "realm poe2",
        "characters as A2", "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("Waiting --the wait is over, `poe2` chosen--> Asking", poe2 + Path{"characters 0 429 300"},
        "wait over",
        "characters as A2; forgets the wait",
        "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("refused again, it waits again", poe2 + Path{"characters 0 429 300", "wait over"},
        "characters 1 429 300",
        "saves the wait; waits 361 s",
        "Re-authenticate | as A | Login off | ! <too many> Acquisition asks again at <time>.",
        "poe2: off +note");

    row("the wait is kept over a restart", poe2_start + Path{"characters 0 429 300"},
        "restart",
        "refresh A2; waits 361 s",
        "Re-authenticate | as A | Login off | ! Your Path of Exile 2 characters cannot be asked for yet. Acquisition asks again at <time>.",
        "poe2: off +note");
    row("whose login asks nothing before it is over",
        poe2_start + Path{"characters 0 429 300", "restart"},
        "grant 1 A3",
        "granted A3; stores A3",
        "Re-authenticate | as A | Login off | ! Your Path of Exile 2 characters cannot be asked for yet. Acquisition asks again at <time>.",
        "poe2: off +note");
    // #870: the box asks to authenticate while nobody is signed in, and only
    // then; the wait stays as it is.
    row("a login that ends in the wait leaves the wait, and the box asks to authenticate",
        poe2_start + Path{"characters 0 429 300", "restart", "grant 1 A3", "timer"},
        "refuse 2",
        "removes the token",
        "Authenticate | nobody | Login off | ! <ended> // Your Path of Exile 2 characters cannot be asked for yet. Acquisition asks again at <time>.",
        "poe2: off \"Authenticate to see your leagues\" +note");
    row("and asks when it is",
        poe2_start + Path{"characters 0 429 300", "restart", "grant 1 A3"},
        "wait over",
        "characters as A3; forgets the wait",
        "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("a stored time that is past is forgotten at the start",
        {"setting realm poe2", "setting poe2_characters_not_before 2020-01-01T00:00:00Z"},
        "start stored",
        "refresh A; forgets the wait", "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("and holds nobody up",
        {"setting realm poe2", "setting poe2_characters_not_before 2020-01-01T00:00:00Z", "start stored"},
        "grant 0 A2",
        "granted A2; characters as A2; stores A2", "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("nor one further away than any wait the login sets: a clock set back",
        {"setting realm poe2", "setting poe2_characters_not_before 2999-01-01T00:00:00Z", "start stored"},
        "grant 0 A2",
        "granted A2; characters as A2; stores A2", "Re-authenticate | as A | Login off",
        "poe2: off +note");
    row("nor what is no time at all",
        {"setting realm poe2", "setting poe2_characters_not_before not a time", "start stored"},
        "grant 0 A2",
        "granted A2; characters as A2; stores A2", "Re-authenticate | as A | Login off",
        "poe2: off +note");
    // clang-format on
}

void LoginDialogTest::leagueLists()
{
    QFETCH(QStringList, path);
    QFETCH(QString, event);
    QFETCH(QString, does);
    QFETCH(QString, says);
    QFETCH(QString, leagues);

    LoginBench bench;
    for (const QString &step : path) {
        const QString problem = bench.event(step);
        QVERIFY2(problem.isEmpty(),
                 qPrintable(QString("on the way, at '%1': %2").arg(step, problem)));
    }
    const QString problem = bench.event(event);
    QVERIFY2(problem.isEmpty(), qPrintable(problem));
    // All three, so that a row that is wrong is read once.
    const QString expected = QString("\n  does:    %1\n  says:    %2\n  leagues: %3")
                                 .arg(does, says, leagues);
    const QString found = QString("\n  does:    %1\n  says:    %2\n  leagues: %3")
                              .arg(bench.does(), bench.says(), bench.leagues());
    QVERIFY2(found == expected, qPrintable("found" + found + "\nexpected" + expected));
}

// #799: on macOS a dialog is a panel, which is put behind another window when
// its desktop is come back to. The login window stands alone, so there it is
// an ordinary window; elsewhere it stays the dialog it was.
void LoginDialogTest::theLoginWindowIsAnOrdinaryWindowOnMacOS()
{
    LoginBench bench;
    QCOMPARE(bench.event("start"), QString());
    const LoginDialog &dialog = bench.window();
#ifdef Q_OS_MACOS
    QCOMPARE(dialog.windowType(), Qt::Window);
    QVERIFY(!dialog.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
#else
    QCOMPARE(dialog.windowType(), Qt::Dialog);
#endif
}

ACQ_TEST_MAIN(LoginDialogTest)
#include "tst_logindialog.moc"
