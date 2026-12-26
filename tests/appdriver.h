// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// The driver (docs/design/scenario-harness.md): the real Application in a
// sandbox (appfixture.h: a temporary data directory, the network answered
// from tests/fixtures/scenes, a clock that skips), driven a line at a time in
// the scenario language and answering in text.
//
// It is what every front end shares: the scenario runner (scenario.cpp) reads
// lines from a file and compares what `check` shows with what the file
// expects; a tool reads them from a person or an agent. The driver knows
// nothing of files, expected lines or Qt Test.
//
// A line is done on a settled application (AppFixture::settle) and the
// application is let settle again before the answer, so no line says how
// long to wait and what a line set off has happened when it answers. With
// the answer come the rules every line is held to: no request the script
// does not answer, no secret in the log, no error logged that no `expect
// log` line named, nothing Qt's model tester objects to, no reset of the
// tree's model inside a refresh. A rule that is broken is the problem of
// the line that broke it, and is told once: the driver goes on, for a front
// end that does.
//
// One driver in a process, and one application in a driver: a process holds
// one user session (appfixture.h says why). `restart` therefore ends the
// driver's application and hands its data directory on, for a driver in a
// new process to start over.
class AppDriver
{
public:
    struct Options
    {
        // How long a line may wait for what it set off itself.
        std::chrono::milliseconds timeout{30000};
        // The data directory a `restart` in the process before this one
        // handed on (Answer::handed_on). The application starts over it at
        // the first line, with the script as new; before() says what that
        // process ran.
        QString handed_on = {};
        // Called with every line logged at info and above, as it is logged,
        // on whichever thread logs it.
        std::function<void(const QString &)> said = {};
    };

    struct Answer
    {
        // Empty when the line was done and every rule holds; otherwise why
        // not, in one or more lines.
        QString problem = {};
        // The application did what the line says. False for a line that is
        // not understood, or names what is not there (a row, a menu item):
        // nothing was done then, and the driver goes on. True with a problem
        // when the line was done and a rule is broken since, or what the
        // line expects to follow did not (`refresh`: no refresh ended).
        bool done = false;
        // For `check <what>`: what is shown, a line each.
        std::optional<QStringList> shown = {};
        // What is shown is not the same at every run (`check log`: a line
        // of the log may hold a path or a time), so it is for reading and
        // not for a file to expect.
        bool varies = false;
        // For `restart`: the data directory the application left, which now
        // belongs to the caller. A driver built with it in another process
        // goes on; one that is never built leaves it to be removed.
        QString handed_on = {};
    };

    // A word of the language: how it is written, and what it does or shows.
    // `script`: it is about the sandbox (what the scripted network answers,
    // what the data directory holds, what was asked of the network), not
    // about the application, and would mean nothing on a real account.
    struct Word
    {
        QString form;
        QString meaning;
        bool script;
    };
    // The lines that do something, and what `check` can show: the tables
    // line() dispatches on.
    static std::vector<Word> words();
    static std::vector<Word> things();

    // True for a data directory a `restart` left: only such a one is taken
    // over, and removed at the end.
    static bool isHandedOn(const QString &directory);

    AppDriver();
    explicit AppDriver(Options options);
    ~AppDriver();
    AppDriver(const AppDriver &) = delete;
    AppDriver &operator=(const AppDriver &) = delete;

    // A line the process before a `restart` ran, in order, before the first
    // line(): its secrets and expected errors still hold, and what it served
    // before `start` is served again.
    void before(const QString &line);

    // Does one line of the scenario language.
    Answer line(const QString &line);

    // The rules of an end: nothing was opened (a dialog, the browser) that
    // no `check` showed, and a logged secret would have been seen.
    Answer end();

    // The main window, or before a login the login window; null before
    // `start`.
    QImage picture();

    // What is new since the last call, for a trace: every request made, and
    // the status bar and the tree where they changed.
    QStringList news();

private:
    class Impl;
    std::unique_ptr<Impl> d;
};
