// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <functional>
#include <memory>
#include <optional>

#include "appsettings.h"
#include "control/controlclient.h"
#include "control/controlserver.h"
#include "control/controltools.h"
#include "testsuite.h"

// The local control's two ends (src/control, #930) with each other. What a
// tool answers in a session is a scenario file (`check control <tool>`); the
// driver of those shares the application's thread and so cannot wait as the
// client of `acquisition control` and `acquisition mcp` does, which is what
// is here.
class ControlTest : public QObject
{
    Q_OBJECT

private slots:
    void aCallFromOutsideIsAnsweredWhileItIsAllowed();
    void theSocketLiesInADirectoryOfItsOwnersAlone();
    void theSettingIsWhatTookEffect();
    void theHelpsExampleIsQuotedForTheShellsOfItsSystem();
    void theHelpSaysWhatEveryExitStatusCovers();
    void aCallTakenAndNotAnsweredEndsWithAStatusOfItsOwn();
    void theInstructionsNameEveryTool();
    void theListSaysWhichToolsReadAndWhichTakeAway();
};

void ControlTest::aCallFromOutsideIsAnsweredWhileItIsAllowed()
{
    const QTemporaryDir temporary;
    const QDir dir(temporary.path());
    AppSettings settings(dir);
    settings.localControl.set(true);
    ControlServer server(settings, dir, [](const mcp::Tool &tool, const QJsonObject &arguments) {
        return mcp::Text(tool.name + " called with " + arguments.keys().join(','));
    });
    QVERIFY(server.isListening());

    // A thread stands for the other process: it blocks on its socket while
    // this one's event loop answers.
    const auto call = [&dir](const QJsonObject &arguments) {
        std::optional<ControlAnswer> answer;
        const std::unique_ptr<QThread> caller(QThread::create(
            [&] { answer = CallControl(dir, "status", arguments, std::chrono::seconds(20)); }));
        caller->start();
        const bool finished = QTest::qWaitFor([&] { return caller->isFinished(); }, 30000);
        caller->wait();
        return finished ? answer : std::nullopt;
    };

    std::optional<ControlAnswer> answer = call({});
    QVERIFY(answer);
    QCOMPARE(answer->outcome, ControlOutcome::Answered);
    QVERIFY(!answer->called.failed);
    QCOMPARE(ControlEndingOf(*answer).status, kControlAnswered);
    QVERIFY(ControlEndingOf(*answer).on_standard_output);
    QCOMPARE(ControlText(answer->called), "status called with ");
    QCOMPARE(server.lastTool(), "status");

    // What the tool's table does not let through is refused before the tool.
    answer = call({{"tab", "Sale"}});
    QVERIFY(answer && (answer->outcome == ControlOutcome::Answered));
    QVERIFY(answer->called.failed);
    QCOMPARE(ControlEndingOf(*answer).status, kControlToolFailed);
    QVERIFY(ControlEndingOf(*answer).on_standard_output);
    QCOMPARE(ControlText(answer->called), "status has no argument `tab`: it takes none");

    server.setAllowed(false);
    QVERIFY(!settings.localControl.get());
    answer = call({});
    QVERIFY(answer);
    QCOMPARE(answer->outcome, ControlOutcome::NotListening);
    QVERIFY(answer->called.failed);
    QCOMPARE(ControlText(answer->called), ControlNotListening(dir));
    QCOMPARE(ControlEndingOf(*answer).status, kControlNotListening);
    QVERIFY(!ControlEndingOf(*answer).on_standard_output);
}

// Where a local socket is a file, its own permissions keep nobody out on
// every system (macOS does not honour them), so the directory it lies in
// does.
void ControlTest::theSocketLiesInADirectoryOfItsOwnersAlone()
{
#ifndef Q_OS_UNIX
    QSKIP("A local socket is a file on Unix only.");
#else
    const QTemporaryDir temporary;
    const QDir dir(temporary.path());
    AppSettings settings(dir);
    settings.localControl.set(true);
    const ControlServer server(settings, dir, [](const mcp::Tool &, const QJsonObject &) {
        return mcp::Text("called");
    });
    QVERIFY(server.isListening());

    const QFileInfo directory(dir.filePath("control"));
    QVERIFY(directory.isDir());
    // The socket's name is made from the canonical path, and a temporary
    // directory is under a link on macOS (/var).
    QCOMPARE(QFileInfo(ControlSocketName(dir)).absolutePath(), directory.canonicalFilePath());
    const QFile::Permissions others = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup
                                      | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
    QCOMPARE(directory.permissions() & others, QFile::Permissions());
    QVERIFY(directory.permission(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
#endif
}

// Where the control does not listen, the setting is off, whether it was
// left on for this start or is switched on now: the menu entry and the
// setting never disagree, and no login listens where the user did not see
// the control on.
void ControlTest::theSettingIsWhatTookEffect()
{
#ifndef Q_OS_UNIX
    QSKIP("A listen that fails is arranged with a file, where a local socket is one.");
#else
    const QTemporaryDir temporary;
    const QDir dir(temporary.path());
    // A file where the control's directory would be.
    QFile in_the_way(dir.filePath("control"));
    QVERIFY(in_the_way.open(QIODevice::WriteOnly));
    in_the_way.close();

    AppSettings settings(dir);
    settings.localControl.set(true);
    ControlServer server(settings, dir, [](const mcp::Tool &, const QJsonObject &) {
        return mcp::Text("called");
    });
    QVERIFY(!server.isListening());
    QVERIFY(!server.problem().isEmpty());
    QVERIFY(!settings.localControl.get());

    server.setAllowed(true);
    QVERIFY(!server.isListening());
    QVERIFY(!server.problem().isEmpty());
    QVERIFY(!settings.localControl.get());

    QVERIFY(in_the_way.remove());
    server.setAllowed(true);
    QVERIFY(server.isListening());
    QVERIFY(server.problem().isEmpty());
    QVERIFY(settings.localControl.get());
#endif
}

// The arguments are one JSON object, and what reaches the tool of it is the
// shell's doing: the single quotes of a POSIX shell give `cmd.exe` and
// Windows PowerShell 5.1 a word that is no JSON (#944). So the example the
// help prints is written for the shells of the system it is printed on.
void ControlTest::theHelpsExampleIsQuotedForTheShellsOfItsSystem()
{
    const QString posix = R"(  acquisition control help '{"topic": "items"}')";
    const QString command_prompt = R"(  acquisition control help "{\"topic\": \"items\"}")";
    const QString powershell_5 = R"(  acquisition control help '{\"topic\": \"items\"}')";
    // The lines of a help that begin so.
    const auto lines = [](const QString &help, const QString &start) {
        return help.split('\n').filter(QRegularExpression("^" + QRegularExpression::escape(start)));
    };

    const QString elsewhere = ControlHelp(false);
    QCOMPARE(lines(elsewhere, posix), QStringList{posix});
    QCOMPARE(lines(elsewhere, command_prompt), QStringList{});
    QCOMPARE(lines(elsewhere, powershell_5), QStringList{});

    const QString on_windows = ControlHelp(true);
    QCOMPARE(lines(on_windows, command_prompt), QStringList{command_prompt + "    Command Prompt"});
    QCOMPARE(lines(on_windows, powershell_5),
             QStringList{powershell_5 + "    PowerShell before 7.3"});
    QCOMPARE(lines(on_windows, posix), QStringList{posix + "        PowerShell 7.3 or later"});

#ifdef Q_OS_WIN
    QCOMPARE(ControlHelp(), on_windows);
#else
    QCOMPARE(ControlHelp(), elsewhere);
#endif
}

// The help says what each status covers: a script reads the status by it.
void ControlTest::theHelpSaysWhatEveryExitStatusCovers()
{
    for (const bool windows_shells : {false, true}) {
        const QString help = ControlHelp(windows_shells);
        QVERIFY2(help.contains("\n  0  the tool answered\n"), qPrintable(help));
        QVERIFY2(help.contains("\n  1  the tool answered that it could not do what was asked\n"),
                 qPrintable(help));
        QVERIFY2(help.contains(
                     "\n  2  the command line is not understood, or names no such tool\n"),
                 qPrintable(help));
        QVERIFY2(help.contains("\n  3  nothing answers for the data directory\n"), qPrintable(help));
        QVERIFY2(help.endsWith("\n  4  Acquisition took the call and did not answer it: whether "
                               "it was done is\n     not known\n"),
                 qPrintable(help));
    }
}

// A call that Acquisition took and did not answer is neither one a tool
// refused nor one nobody heard: whether it was done is not known, and a
// script has to be able to tell (#967). Here something takes the call as
// Acquisition does, and says nothing or hangs up.
void ControlTest::aCallTakenAndNotAnsweredEndsWithAStatusOfItsOwn()
{
    const QTemporaryDir temporary;
    const QDir dir(temporary.path());
    // Where the socket is a file it lies in a directory of the control's.
    QVERIFY(dir.mkpath("control"));
    QLocalServer taker;
    bool hangs_up = false;
    connect(&taker, &QLocalServer::newConnection, &taker, [&] {
        QLocalSocket *taken = taker.nextPendingConnection();
        if (hangs_up) {
            taken->abort();
        }
    });
    QVERIFY2(taker.listen(ControlSocketName(dir)), qPrintable(taker.errorString()));

    // A thread stands for the other process, as above.
    const auto in_a_thread = [](const std::function<void()> &work) {
        const std::unique_ptr<QThread> caller(QThread::create(work));
        caller->start();
        const bool finished = QTest::qWaitFor([&] { return caller->isFinished(); }, 30000);
        caller->wait();
        return finished;
    };

    // No answer in time.
    ControlAnswer answer;
    QVERIFY(in_a_thread([&] { answer = CallControl(dir, "status", {}, std::chrono::seconds(1)); }));
    QCOMPARE(answer.outcome, ControlOutcome::Unanswered);
    QVERIFY(answer.called.failed);
    QCOMPARE(ControlText(answer.called), "Acquisition did not answer `status` within 1 seconds.");
    QCOMPARE(ControlEndingOf(answer).status, kControlUnanswered);
    QVERIFY(!ControlEndingOf(answer).on_standard_output);

    // The connection closed, and the whole of `acquisition control status`.
    hangs_up = true;
    int status = -1;
    QVERIFY(in_a_thread([&] {
        status = RunControlMode(ControlMode::Control,
                                {"status", "--data-dir", dir.path()},
                                dir.path());
    }));
    QCOMPARE(status, kControlUnanswered);
}

// An agent's client loads the server's instructions and the names of the
// tools when a session starts, and a tool's description only once the tool
// is asked for (#985). So the instructions say of each tool, in a clause,
// what it is for: a tool added to the table and not named there fails here.
void ControlTest::theInstructionsNameEveryTool()
{
    const QString instructions = ControlServerInfo().instructions;
    QStringList unnamed;
    for (const ControlTool &tool : ControlTools()) {
        if (!instructions.contains(QString("`%1`").arg(tool.name))) {
            unnamed << tool.name;
        }
    }
    QVERIFY2(unnamed.isEmpty(),
             qPrintable(QString("the instructions do not name `%1`:\n%2")
                            .arg(unnamed.join("`, `"), instructions)));
}

// The protocol's annotations of each tool, as the list of the tools gives
// them to a client, which can ask its user before a tool that acts. They
// are written from the tool's kind in the table (ControlKind). A tool that
// looks only reads. Of a tool that acts the list says whether it can take
// something away for good, and the protocol reads a tool that does not say
// as one that can. `open_search` can: it replaces the filters a search tab
// had, and nothing keeps them. So can `close_search`, which closes a tab.
void ControlTest::theListSaysWhichToolsReadAndWhichTakeAway()
{
    mcp::Protocol protocol(ControlServerInfo(),
                           ControlToolList(),
                           [](const mcp::Tool &, const QJsonObject &) { return mcp::Text({}); });
    const QJsonObject meta{{"io.modelcontextprotocol/protocolVersion", "2026-07-28"},
                           {"io.modelcontextprotocol/clientCapabilities", QJsonObject()}};
    const auto listed = protocol.message(mcp::Line({{"jsonrpc", "2.0"},
                                                    {"id", 1},
                                                    {"method", "tools/list"},
                                                    {"params", QJsonObject{{"_meta", meta}}}}));
    QVERIFY(listed);
    QStringList said;
    for (const QJsonValue listing : listed->value("result").toObject().value("tools").toArray()) {
        const QJsonObject tool = listing.toObject();
        said << tool.value("name").toString() + " "
                    + QString::fromUtf8(QJsonDocument(tool.value("annotations").toObject())
                                            .toJson(QJsonDocument::Compact));
    }
    QCOMPARE(said,
             QStringList({
                 R"(status {"readOnlyHint":true})",
                 R"(tabs {"readOnlyHint":true})",
                 R"(menu {"destructiveHint":false,"readOnlyHint":false})",
                 R"(refresh {"destructiveHint":false,"readOnlyHint":false})",
                 R"(check {"destructiveHint":false,"readOnlyHint":false})",
                 R"(items {"readOnlyHint":true})",
                 R"(show {"readOnlyHint":true})",
                 R"(searches {"readOnlyHint":true})",
                 R"(open_search {"destructiveHint":true,"readOnlyHint":false})",
                 R"(close_search {"destructiveHint":true,"readOnlyHint":false})",
                 R"(help {"readOnlyHint":true})",
             }));
}

ACQ_TEST_MAIN(ControlTest)

#include "tst_control.moc"
