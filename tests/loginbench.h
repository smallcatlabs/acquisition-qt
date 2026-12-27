// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <memory>

class LoginDialog;

// The login on a bench: the application's OAuthManager and its login window
// over a temporary directory and a network whose requests the test answers by
// hand, in any order. Nothing else of the application is built: what a
// session does with a login is the scenario files' (tests/scenarios).
//
// A test does one event at a time and reads what came of it, as text: the
// state of the login's machine, what the event did, and what the window says.
// tst_oauthmanager and tst_logindialog hold the rules of the login as tables
// of such rows.
//
// Events. Before `start`:
//   setting <key> [<value>]  a line of settings.ini; no value takes it away.
//                            It holds realm=pc and league=Hardcore
//   leagues at once          every league list asked for is answered when it
//                            is asked, with `Standard, Hardcore`
//   start                    the login window is built; `start stored` over a
//                            login an earlier run stored, of account A
// The browser login:
//   authenticate             the Authenticate button
//   redirect                 the browser comes back with a code for the
//                            attempt that waits
//   redirect again           the last redirect, sent again
//   redirect wrong           a code, with another state
//   redirect stale           a code, with the state of the attempt before
//   redirect denied          `error=access_denied` with a description; `denied
//                            wrong` the same with another state
//   redirect bare            the state and nothing else
//   redirect tokens          tokens where the code should be
// The token endpoint, whose requests are counted from 0:
//   grant <n> <T> [<s>]      request n is granted the token T, which expires
//                            in s seconds (36000). T names the tokens; its
//                            account is T without its digits (A2 is A's)
//   grant <n> <T> bare       the same, without a refresh token
//   refuse <n> [<error>]     HTTP 400 naming invalid_grant, or the error
//                            given, with a description
//   answer <n> <status> [<retry-after>]   that status, naming an error
//   answer <n> 503 page      a 503 with a page for a body
//   fail <n>                 no answer: the connection is refused
//   timeout <n>              no answer in time: Qt has closed the reply
// The login held:
//   timer                    the refresh timer fires
//   reject <T>               the API answers 401 to a request with T's
//                            access token
//   asleep <ms>              the computer sleeps: nothing runs for that long,
//                            no timer either
// The window:
//   login                    Login, pressed while it is offered; the bench
//                            answers as the application does when it can
//                            start the session (LoginDialog::AcceptLogin)
//   login refused            the same, answered as when it cannot
//   press login              what a press does, though Login is not offered
//   league <name>            chosen in the league box; `league none` for none
//   realm <name>             chosen in the realm box, as a user chooses
//   restart                  the application is quit and started again
// The league lists, each counted from 0:
//   leagues <n> ok|of <a, b>|empty|page|fail   request n for a league list is
//                            answered: Standard and Hardcore, those leagues,
//                            a list of none, a page, or not at all
//   characters <n> two|in <league>|none|page|fail|401|429 [<retry-after>]
//                            request n for the characters: the scene
//                            poe2-characters-two-leagues, one character in
//                            that league (`in nothing`: in none), no
//                            character, a page, no answer, or that status
//   wait over                the wait before the characters are asked for
//                            again is over
//
// What the window says is written with these names for its longer lines
// (LoginBench::named):
//   <ended>     The stored login was refused by Path of Exile. Please
//               authenticate again.
//   <retrying>  Could not refresh the stored login: the Path of Exile server
//               could not be reached. Trying again.
//   <mismatch>  Authentication failed: the reply from the browser did not
//               match this login attempt.
//   <no token>  Authentication failed: no token was received from Path of
//               Exile.
//   <no league> Please select a league before logging in.
//   <no character>  This account has no Path of Exile 2 character in a
//               league. Once it has one, restart Acquisition.
//   <too many>  Path of Exile allows no more requests for this account's
//               characters for now.
// and a time it names, with the day if it names one, is written <time>.
//
// Every event is held to the rules a table would otherwise repeat in each
// row; event() names the one that is broken:
//   - stateChanged is heard for every change of the login's state and for
//     nothing else, and an Ended login has left no token in the store;
//   - a token is in force, for the API's requests, before anybody hears of it;
//   - every request to the token endpoint carries its transfer timeout (F60),
//     the client's id and no client secret; an exchange carries the code the
//     redirect brought, the redirect address of its attempt and the verifier
//     that attempt's challenge was made from;
//   - every attempt opens the authorize address with a state and a challenge
//     of its own and a loopback redirect, and one listener is open exactly
//     while a browser login is under way, none otherwise;
//   - a league list is asked for without the login's token (#737), and the
//     characters with the API's transfer timeout;
//   - an error is shown as written, never rendered, and the label is hidden
//     exactly when it is empty; a time it says the characters are asked for
//     again at is when the window's wait ends, with the day exactly when
//     that is not today;
//   - no token, code, verifier or state is in the log, the application's
//     or Qt's.
class LoginBench
{
public:
    LoginBench();
    ~LoginBench();
    LoginBench(const LoginBench &) = delete;
    LoginBench &operator=(const LoginBench &) = delete;

    // Does one event. Empty when it was done and every rule holds; otherwise
    // why it could not be done, or the rules that are broken since.
    QString event(const QString &event);

    // The machine's two regions, the account of the login held and when the
    // refresh timer fires, in seconds: "Active / NoBrowser / A / due 35700".
    QString state() const;
    // What the last event did, in this order: what was heard of the manager
    // (`granted A`, `failed`), the requests sent (`refresh A`: with A's
    // refresh token; `exchange`; `leagues pc`; `characters as A`), the
    // requests dropped, the token stored or removed, the browser opened, the
    // session asked for and how it was answered, the settings saved, the wait
    // begun.
    QString does() const;
    // The login window: the Authenticate button, who is authenticated, whether
    // Login is offered, and after `!` the error it shows.
    QString says() const;
    // The league box: the realm, the league chosen or the placeholder, the
    // leagues offered; `off` while none can be chosen, `typed` where a league
    // can be typed, `+note` where the realm's note is shown.
    QString leagues() const;

    // The name a line of the window is written with, or the line.
    static QString named(const QString &text);

    // From here to the end of the test function a warning fails it, as
    // QTest::failOnWarning() does, but for one warning that is no row's: on
    // macOS the first font a process resolves can bring "Populating font
    // family aliases took N ms", when the font asked for is not installed
    // and the lookup was slow (#952).
    static void failOnWarnings();

    LoginDialog &window() const;

private:
    class Impl;
    std::unique_ptr<Impl> d;
};
