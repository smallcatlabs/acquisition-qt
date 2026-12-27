// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <memory>
#include <optional>

#include "appsettings.h"
#include "control/controlclient.h"
#include "control/controlserver.h"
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
    QVERIFY(answer->reached);
    QVERIFY(!answer->called.failed);
    QCOMPARE(ControlText(answer->called), "status called with ");
    QCOMPARE(server.lastTool(), "status");

    // What the tool's table does not let through is refused before the tool.
    answer = call({{"tab", "Sale"}});
    QVERIFY(answer && answer->reached);
    QVERIFY(answer->called.failed);
    QCOMPARE(ControlText(answer->called), "status has no argument `tab`: it takes none");

    server.setAllowed(false);
    QVERIFY(!settings.localControl.get());
    answer = call({});
    QVERIFY(answer);
    QVERIFY(!answer->reached);
    QVERIFY(answer->called.failed);
    QCOMPARE(ControlText(answer->called), ControlNotListening(dir));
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
    QCOMPARE(QFileInfo(ControlSocketName(dir)).absolutePath(), directory.absoluteFilePath());
    const QFile::Permissions others = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup
                                      | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
    QCOMPARE(directory.permissions() & others, QFile::Permissions());
    QVERIFY(directory.permission(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
#endif
}

ACQ_TEST_MAIN(ControlTest)

#include "tst_control.moc"
