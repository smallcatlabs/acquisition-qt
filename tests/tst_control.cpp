// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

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
namespace {

    // A tool that answers at once, and the same whatever it is called with.
    const mcp::Protocol::Call kAnswersCalled =
        [](const mcp::Tool &, const QJsonObject &, const mcp::Protocol::Answer &answer) {
            answer(mcp::text("called"));
        };

} // namespace

class ControlTest : public QObject
{
    Q_OBJECT

private slots:
    void aCallFromOutsideIsAnsweredWhileItIsAllowed();
    void aCallThatAnswersLaterKeepsNoOtherCallBehindIt();
    void anAnswerThatComesLaterIsDroppedWhereNobodyIsLeftToTakeIt();
    void theMcpServerKeepsNoCallBehindOneThatWaits();
    void theSocketLiesInADirectoryOfItsOwnersAlone();
    void theSettingIsWhatTookEffect();
    void theHelpsExampleIsQuotedForTheShellsOfItsSystem();
    void theHelpSaysWhatEveryExitStatusCovers();
    void aCallTakenAndNotAnsweredEndsWithAStatusOfItsOwn();
    void theInstructionsNameEveryTool();
    void theListSaysWhichToolsOnlyRead();
};

void ControlTest::aCallFromOutsideIsAnsweredWhileItIsAllowed()
{
    const QTemporaryDir temporary;
    const QDir dir(temporary.path());
    AppSettings settings(dir);
    settings.localControl.set(true);
    ControlServer server(settings,
                         dir,
                         [](const mcp::Tool &tool,
                            const QJsonObject &arguments,
                            const mcp::Protocol::Answer &answer) {
                             answer(mcp::text(tool.name + " called with "
                                              + arguments.keys().join(',')));
                         });
    QVERIFY(server.isListening());

    // A thread stands for the other process: it blocks on its socket while
    // this one's event loop answers.
    const auto call = [&dir](const QJsonObject &arguments) {
        std::optional<ControlAnswer> answer;
        const std::unique_ptr<QThread> caller(QThread::create(
            [&] { answer = callControl(dir, "status", arguments, std::chrono::seconds(20)); }));
        caller->start();
        const bool finished = QTest::qWaitFor([&] { return caller->isFinished(); }, 30000);
        caller->wait();
        return finished ? answer : std::nullopt;
    };

    std::optional<ControlAnswer> answer = call({});
    QVERIFY(answer);
    QCOMPARE(answer->outcome, ControlOutcome::Answered);
    QVERIFY(!answer->called.failed);
    QCOMPARE(controlEndingOf(*answer).status, kControlAnswered);
    QVERIFY(controlEndingOf(*answer).on_standard_output);
    QCOMPARE(controlText(answer->called), "status called with ");
    QCOMPARE(server.lastTool(), "status");

    // What the tool's table does not let through is refused before the tool.
    answer = call({{"tab", "Sale"}});
    QVERIFY(answer && (answer->outcome == ControlOutcome::Answered));
    QVERIFY(answer->called.failed);
    QCOMPARE(controlEndingOf(*answer).status, kControlToolFailed);
    QVERIFY(controlEndingOf(*answer).on_standard_output);
    QCOMPARE(controlText(answer->called), "status has no argument `tab`: it takes `wait`");

    server.setAllowed(false);
    QVERIFY(!settings.localControl.get());
    answer = call({});
    QVERIFY(answer);
    QCOMPARE(answer->outcome, ControlOutcome::NotListening);
    QVERIFY(answer->called.failed);
    QCOMPARE(controlText(answer->called), controlNotListening(dir));
    QCOMPARE(controlEndingOf(*answer).status, kControlNotListening);
    QVERIFY(!controlEndingOf(*answer).on_standard_output);
}

// A tool may answer later (mcp::Protocol::Call), as one that waits for a
// refresh does (#985). A call has a connection of its own, and the
// application reads and answers every connection meanwhile: here `status`
// keeps its answer, and `places`, called after it, is answered first.
void ControlTest::aCallThatAnswersLaterKeepsNoOtherCallBehindIt()
{
    const QTemporaryDir temporary;
    const QDir dir(temporary.path());
    AppSettings settings(dir);
    settings.localControl.set(true);
    std::vector<mcp::Protocol::Answer> kept;
    ControlServer server(settings,
                         dir,
                         [&kept](const mcp::Tool &tool,
                                 const QJsonObject &,
                                 mcp::Protocol::Answer answer) {
                             if (tool.name == "status") {
                                 kept.push_back(std::move(answer));
                             } else {
                                 answer(mcp::text(tool.name + " answered at once"));
                             }
                         });
    QVERIFY(server.isListening());

    // A thread for each call stands for a process of its own, as above.
    const auto calling = [&dir](const QString &tool, std::optional<ControlAnswer> &answer) {
        std::unique_ptr<QThread> caller(QThread::create([&dir, &answer, tool] {
            answer = callControl(dir, tool, {}, std::chrono::seconds(20));
        }));
        caller->start();
        return caller;
    };

    std::optional<ControlAnswer> waited_for;
    const std::unique_ptr<QThread> waits = calling("status", waited_for);
    if (!QTest::qWaitFor([&] { return kept.size() == 1; }, 30000)) {
        waits->wait();
        QFAIL("the call of `status` did not arrive");
    }

    std::optional<ControlAnswer> at_once;
    const std::unique_ptr<QThread> asks = calling("places", at_once);
    const bool answered = QTest::qWaitFor([&] { return asks->isFinished(); }, 30000);
    // Whatever was seen, nothing is left blocked on its socket: the test
    // ends, and says what it saw.
    const bool still_waiting = !waits->isFinished();
    kept.front()(mcp::text("status answered later"));
    const bool then_answered = QTest::qWaitFor([&] { return waits->isFinished(); }, 30000);
    asks->wait();
    waits->wait();

    QVERIFY(answered);
    QVERIFY(at_once && (at_once->outcome == ControlOutcome::Answered));
    QCOMPARE(controlText(at_once->called), "places answered at once");
    QVERIFY(still_waiting);
    QVERIFY(then_answered);
    QVERIFY(waited_for && (waited_for->outcome == ControlOutcome::Answered));
    QCOMPARE(controlText(waited_for->called), "status answered later");
}

// An answer that comes later can come to nobody: its client has left, or the
// user has switched the control off, which closes every connection. The
// answer is dropped then, and the client of a control that was switched off
// is told what it is told of any connection that closed.
void ControlTest::anAnswerThatComesLaterIsDroppedWhereNobodyIsLeftToTakeIt()
{
    const QTemporaryDir temporary;
    const QDir dir(temporary.path());
    AppSettings settings(dir);
    settings.localControl.set(true);
    std::vector<mcp::Protocol::Answer> kept;
    ControlServer server(settings,
                         dir,
                         [&kept](const mcp::Tool &,
                                 const QJsonObject &,
                                 mcp::Protocol::Answer answer) {
                             kept.push_back(std::move(answer));
                         });
    QVERIFY(server.isListening());

    // A client that leaves before it is answered.
    {
        QLocalSocket client;
        client.connectToServer(controlSocketName(dir));
        QVERIFY(client.waitForConnected(2000));
        client.write(mcp::line(mcp::callRequest("status", {})));
        QVERIFY(QTest::qWaitFor([&] { return kept.size() == 1; }, 30000));
    }
    QVERIFY(QTest::qWaitFor([&] { return server.findChildren<QLocalSocket *>().isEmpty(); }, 30000));
    kept.at(0)(mcp::text("too late"));

    // The control switched off under a call that waits.
    ControlAnswer answer;
    const std::unique_ptr<QThread> caller(QThread::create(
        [&] { answer = callControl(dir, "status", {}, std::chrono::seconds(20)); }));
    caller->start();
    const bool taken = QTest::qWaitFor([&] { return kept.size() == 2; }, 30000);
    server.setAllowed(false);
    const bool finished = QTest::qWaitFor([&] { return caller->isFinished(); }, 30000);
    caller->wait();
    QVERIFY(taken);
    QVERIFY(finished);
    QCOMPARE(answer.outcome, ControlOutcome::Unanswered);
    QCOMPARE(controlText(answer.called),
             "Acquisition closed the connection before it answered `status`.");
    kept.at(1)(mcp::text("too late"));
    // And after the connection is gone for good.
    QVERIFY(QTest::qWaitFor([&] { return server.findChildren<QLocalSocket *>().isEmpty(); }, 30000));
    kept.at(1)(mcp::text("too late"));
}

// `acquisition mcp` is one pipe to its client, and a client sends calls side
// by side (#985). So a call that waits keeps none behind it there either: the
// server makes each call on a thread of its own and writes the answers as
// they come, which their ids tell apart. And where its input ends while an
// answer is owed, it waits for that answer before it leaves. Here the real
// executable is the server, and what it calls is this test's: `status`
// keeps its answer, and `places` answers at once.
void ControlTest::theMcpServerKeepsNoCallBehindOneThatWaits()
{
    const QString acquisition = qEnvironmentVariable("ACQ_ACQUISITION");
    if (acquisition.isEmpty()) {
        QSKIP("ACQ_ACQUISITION does not name the `acquisition` executable; ctest sets it "
              "(tests/CMakeLists.txt)");
    }
    const QTemporaryDir temporary;
    const QDir dir(temporary.path());
    AppSettings settings(dir);
    settings.localControl.set(true);
    std::vector<mcp::Protocol::Answer> kept;
    ControlServer server(settings,
                         dir,
                         [&kept](const mcp::Tool &tool,
                                 const QJsonObject &,
                                 mcp::Protocol::Answer answer) {
                             if (tool.name == "status") {
                                 kept.push_back(std::move(answer));
                             } else {
                                 answer(mcp::text(tool.name + " answered at once"));
                             }
                         });
    QVERIFY(server.isListening());

    QProcess mcp_server;
    mcp_server.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    mcp_server.start(acquisition, {"mcp", "--data-dir", dir.path()});
    QVERIFY2(mcp_server.waitForStarted(), qPrintable(mcp_server.errorString()));
    const auto call = [&mcp_server](int id, const QString &tool) {
        QJsonObject request = mcp::callRequest(tool, {});
        request.insert("id", id);
        mcp_server.write(mcp::line(request));
    };
    // What the server has answered so far, by the id of the request: the
    // text of each answer.
    QMap<int, QString> answers;
    const auto answered = [&](int id) {
        while (mcp_server.canReadLine()) {
            const QByteArray line = mcp_server.readLine();
            const QJsonObject answer = QJsonDocument::fromJson(line).object();
            const auto read = mcp::readCallAnswer(line);
            answers.insert(answer.value("id").toInt(), read ? controlText(*read) : read.error());
        }
        return answers.contains(id);
    };

    call(1, "status");
    QVERIFY(QTest::qWaitFor([&] { return kept.size() == 1; }, 20000));
    call(2, "places");
    // Less than a call waits for its answer (CallControl): a server that
    // answered one call after the other would get here only after that.
    QVERIFY(QTest::qWaitFor([&] { return answered(2); }, 20000));
    QCOMPARE(answers.value(2), "places answered at once");
    QVERIFY(!answered(1));

    // The input ends, and an answer is still owed.
    mcp_server.closeWriteChannel();
    QTest::qWait(500);
    QCOMPARE(mcp_server.state(), QProcess::Running);
    QVERIFY(!answered(1));
    kept.front()(mcp::text("status answered later"));
    QVERIFY(QTest::qWaitFor([&] { return answered(1); }, 20000));
    QCOMPARE(answers.value(1), "status answered later");
    QVERIFY(QTest::qWaitFor([&] { return mcp_server.state() == QProcess::NotRunning; }, 20000));
    QCOMPARE(mcp_server.exitStatus(), QProcess::NormalExit);
    QCOMPARE(mcp_server.exitCode(), 0);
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
    const ControlServer server(settings, dir, kAnswersCalled);
    QVERIFY(server.isListening());

    const QFileInfo directory(dir.filePath("control"));
    QVERIFY(directory.isDir());
    // The socket's name is made from the canonical path, and a temporary
    // directory is under a link on macOS (/var).
    QCOMPARE(QFileInfo(controlSocketName(dir)).absolutePath(), directory.canonicalFilePath());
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
    ControlServer server(settings, dir, kAnswersCalled);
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

    const QString elsewhere = controlHelp(false);
    QCOMPARE(lines(elsewhere, posix), QStringList{posix});
    QCOMPARE(lines(elsewhere, command_prompt), QStringList{});
    QCOMPARE(lines(elsewhere, powershell_5), QStringList{});

    const QString on_windows = controlHelp(true);
    QCOMPARE(lines(on_windows, command_prompt), QStringList{command_prompt + "    Command Prompt"});
    QCOMPARE(lines(on_windows, powershell_5),
             QStringList{powershell_5 + "    PowerShell before 7.3"});
    QCOMPARE(lines(on_windows, posix), QStringList{posix + "        PowerShell 7.3 or later"});

#ifdef Q_OS_WIN
    QCOMPARE(controlHelp(), on_windows);
#else
    QCOMPARE(controlHelp(), elsewhere);
#endif
}

// The help says what each status covers: a script reads the status by it.
void ControlTest::theHelpSaysWhatEveryExitStatusCovers()
{
    for (const bool windows_shells : {false, true}) {
        const QString help = controlHelp(windows_shells);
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
    QVERIFY2(taker.listen(controlSocketName(dir)), qPrintable(taker.errorString()));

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
    QVERIFY(in_a_thread([&] { answer = callControl(dir, "status", {}, std::chrono::seconds(1)); }));
    QCOMPARE(answer.outcome, ControlOutcome::Unanswered);
    QVERIFY(answer.called.failed);
    QCOMPARE(controlText(answer.called), "Acquisition did not answer `status` within 1 seconds.");
    QCOMPARE(controlEndingOf(answer).status, kControlUnanswered);
    QVERIFY(!controlEndingOf(answer).on_standard_output);

    // The connection closed, and the whole of `acquisition control status`.
    hangs_up = true;
    int status = -1;
    QVERIFY(in_a_thread([&] {
        status = runControlMode(ControlMode::Control,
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
    const QString instructions = controlServerInfo().instructions;
    QStringList unnamed;
    for (const ControlTool &tool : controlTools()) {
        if (!instructions.contains(QString("`%1`").arg(tool.name))) {
            unnamed << tool.name;
        }
    }
    QVERIFY2(unnamed.isEmpty(),
             qPrintable(QString("the instructions do not name `%1`:\n%2")
                            .arg(unnamed.join("`, `"), instructions)));
}

// The protocol's annotation of each tool, as the list of the tools gives it
// to a client, which can ask its user before a tool that acts. It is
// written from the tool's kind in the table (ControlKind): a tool that
// looks only reads.
void ControlTest::theListSaysWhichToolsOnlyRead()
{
    mcp::Protocol protocol(controlServerInfo(), controlToolList(), kAnswersCalled);
    const QJsonObject meta{{"io.modelcontextprotocol/protocolVersion", "2026-07-28"},
                           {"io.modelcontextprotocol/clientCapabilities", QJsonObject()}};
    std::optional<QJsonObject> listed;
    protocol.message(mcp::line({{"jsonrpc", "2.0"},
                                {"id", 1},
                                {"method", "tools/list"},
                                {"params", QJsonObject{{"_meta", meta}}}}),
                     [&listed](const QJsonObject &answer) { listed = answer; });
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
                 R"(places {"readOnlyHint":true})",
                 R"(refresh {"readOnlyHint":false})",
                 R"(check {"readOnlyHint":false})",
                 R"(items {"readOnlyHint":true})",
                 R"(searches {"readOnlyHint":true})",
                 R"(open_search {"readOnlyHint":false})",
                 R"(close_search {"readOnlyHint":false})",
                 R"(help {"readOnlyHint":true})",
             }));
}

ACQ_TEST_MAIN(ControlTest)

#include "tst_control.moc"
