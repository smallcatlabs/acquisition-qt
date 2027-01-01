// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controlclient.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QThread>

#include <cstdio>
#include <memory>
#include <vector>

#include "control/controltools.h"

QString controlSocketName(const QDir &data_dir)
{
    // The same directory by any way of writing it; one that is not there
    // yet has no canonical path.
    QString path = data_dir.canonicalPath();
    if (path.isEmpty()) {
        path = QDir::cleanPath(data_dir.absolutePath());
    }
#ifdef Q_OS_WIN
    const QByteArray hash = QCryptographicHash::hash(path.toLower().toUtf8(),
                                                     QCryptographicHash::Sha256);
    return "acquisition-control-" + QString::fromLatin1(hash.toHex().left(32));
#else
    return path + "/control/socket";
#endif
}

QString controlNotListening(const QDir &data_dir)
{
    return QString("Nothing answers for the data directory %1: Acquisition is not running on it, "
                   "nobody is logged in to it, or its menu entry Settings > Allow local control "
                   "is switched off.")
        .arg(QDir::toNativeSeparators(data_dir.absolutePath()));
}

QString controlText(const mcp::Called &called)
{
    QStringList texts;
    for (const QJsonValue &part : called.content) {
        if (part.toObject().value("type").toString() == "text") {
            texts << part.toObject().value("text").toString();
        }
    }
    return texts.join('\n');
}

ControlAnswer callControl(const QDir &data_dir,
                          const QString &tool,
                          const QJsonObject &arguments,
                          std::chrono::milliseconds timeout)
{
    QLocalSocket socket;
    socket.connectToServer(controlSocketName(data_dir));
    if (!socket.waitForConnected(2000)) {
        return {mcp::text(controlNotListening(data_dir), true), ControlOutcome::NotListening};
    }
    socket.write(mcp::line(mcp::callRequest(tool, arguments)));
    const QDeadlineTimer deadline(timeout);
    while (!socket.canReadLine()) {
        if (!socket.waitForReadyRead(int(deadline.remainingTime()))) {
            const QString why = (socket.state() == QLocalSocket::ConnectedState)
                                    ? QString("Acquisition did not answer `%1` within %2 seconds.")
                                          .arg(tool)
                                          .arg(timeout.count() / 1000)
                                    : QString("Acquisition closed the connection before it "
                                              "answered `%1`.")
                                          .arg(tool);
            return {mcp::text(why, true), ControlOutcome::Unanswered};
        }
    }
    const auto answer = mcp::readCallAnswer(socket.readLine());
    if (!answer) {
        return {mcp::text("Acquisition refused the call: " + answer.error(), true),
                ControlOutcome::Answered};
    }
    return {*answer, ControlOutcome::Answered};
}

ControlEnding controlEndingOf(const ControlAnswer &answer)
{
    switch (answer.outcome) {
    case ControlOutcome::NotListening:
        return {kControlNotListening, false};
    case ControlOutcome::Unanswered:
        return {kControlUnanswered, false};
    case ControlOutcome::Answered:
        break;
    }
    return {answer.called.failed ? kControlToolFailed : kControlAnswered, true};
}

std::optional<ControlMode> controlModeOf(int argc, char *argv[])
{
    if (argc < 2) {
        return std::nullopt;
    }
    const QByteArray first(argv[1]);
    if (first == "control") {
        return ControlMode::Control;
    }
    if (first == "mcp") {
        return ControlMode::Mcp;
    }
    return std::nullopt;
}

QString controlHelp()
{
#ifdef Q_OS_WIN
    return controlHelp(true);
#else
    return controlHelp(false);
#endif
}

QString controlHelp(bool windows_shells)
{
    QStringList lines{
        "Usage: acquisition control [<tool> [<arguments>]] [--data-dir <directory>]",
        "       acquisition mcp [--data-dir <directory>]",
        "",
        "control: calls one tool of the Acquisition that is running and prints what it answers.",
        "<arguments> is one JSON object, {\"name\": value}; a tool that takes none needs none.",
        "mcp: the same tools for an agent's client, as a Model Context Protocol server on",
        "standard input and output.",
        "",
        "Both work only while Acquisition is running on the data directory (--data-dir, as",
        "Acquisition itself takes it; its own by default), somebody is logged in to it, and its",
        "menu entry Settings > Allow local control is switched on.",
        "",
        "Tools:",
    };
    for (const ControlTool &tool : controlTools()) {
        lines << QString("  %1 (%2): %3")
                     .arg(tool.name,
                          (tool.kind == ControlKind::Look) ? "looks" : "acts",
                          tool.summary);
        for (const ControlArgument &argument : tool.arguments) {
            lines << QString("      %1 (%2%3): %4")
                         .arg(argument.name,
                              argumentType(argument),
                              argument.required ? ", required" : "",
                              argument.schema.value("description").toString());
        }
    }
    // The JSON reaches the tool as one word only as the shell quotes it: the
    // single quotes of a POSIX shell give `cmd.exe` and Windows PowerShell
    // 5.1 a word that is no JSON.
    lines << ""
          << "A tool or an argument in full, also while no Acquisition runs:";
    if (windows_shells) {
        lines << R"(  acquisition control help "{\"topic\": \"items\"}"    Command Prompt)"
              << R"(  acquisition control help '{\"topic\": \"items\"}'    PowerShell before 7.3)"
              << R"(  acquisition control help '{"topic": "items"}'        PowerShell 7.3 or later)";
    } else {
        lines << R"(  acquisition control help '{"topic": "items"}')";
    }
    lines << ""
          << "Exit status of control:" << QString("  %1  the tool answered").arg(kControlAnswered)
          << QString("  %1  the tool answered that it could not do what was asked")
                 .arg(kControlToolFailed)
          << QString("  %1  the command line is not understood, or names no such tool")
                 .arg(kControlUsage)
          << QString("  %1  nothing answers for the data directory").arg(kControlNotListening)
          << QString(
                 "  %1  Acquisition took the call and did not answer it: whether it was done is")
                 .arg(kControlUnanswered)
          << "     not known";
    return lines.join('\n') + '\n';
}

namespace {

    void print(std::FILE *to, const QString &text)
    {
        const QByteArray bytes = text.toUtf8() + (text.endsWith('\n') ? "" : "\n");
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), to);
        std::fflush(to);
    }

    int usage(const QString &why)
    {
        // Not the help: it describes every tool in full, and whoever
        // mistyped a name reads all that is printed, an agent too.
        QStringList names;
        for (const ControlTool &tool : controlTools()) {
            names << QString("`%1`").arg(tool.name);
        }
        print(stderr,
              QString("acquisition: %1\nThe tools are %2. `acquisition control` alone prints the "
                      "help: what each tool does and takes.")
                  .arg(why, names.join(", ")));
        return kControlUsage;
    }

    // What a tool answers. `help` is answered here, from the table, as the
    // list of the tools is: it needs no Acquisition. Every other tool is the
    // application's, and so is the one topic of `help` that the table does
    // not hold (kFiltersTopic).
    ControlAnswer answer(const QDir &data_dir, const QString &tool, const QJsonObject &arguments)
    {
        const ControlTool *known = findControlTool(tool);
        if (known && (known->id == ControlToolId::Help)) {
            if (const auto said = controlHelpAnswer(arguments)) {
                return {*said, ControlOutcome::Answered};
            }
        }
        return callControl(data_dir, tool, arguments);
    }

    int control(const QStringList &given, const QDir &data_dir)
    {
        if (given.isEmpty()) {
            print(stdout, controlHelp());
            return kControlAnswered;
        }
        const ControlTool *tool = findControlTool(given.first());
        if (!tool) {
            return usage(QString("there is no tool `%1`").arg(given.first()));
        }
        if (given.size() > 2) {
            return usage("the arguments are one JSON object, quoted as one word");
        }
        QJsonObject arguments;
        if (given.size() == 2) {
            const QJsonDocument document = QJsonDocument::fromJson(given.at(1).toUtf8());
            if (!document.isObject()) {
                return usage("the arguments are not a JSON object: " + given.at(1));
            }
            arguments = document.object();
        }
        const ControlAnswer answer = ::answer(data_dir, tool->name, arguments);
        const ControlEnding ending = controlEndingOf(answer);
        print(ending.on_standard_output ? stdout : stderr, controlText(answer.called));
        return ending.status;
    }

} // namespace

int runControlMode(ControlMode mode, const QStringList &arguments, const QString &default_data_dir)
{
    // parse() and not process(): what is wrong with the command line is
    // said on standard error, never in a message box.
    QCommandLineParser parser;
    QCommandLineOption option_data_dir("data-dir", "Acquisition's data directory.", "directory");
    option_data_dir.setDefaultValue(default_data_dir);
    QCommandLineOption option_help({"h", "help"}, "Prints the help.");
    parser.addOption(option_data_dir);
    parser.addOption(option_help);
    if (!parser.parse(QStringList{"acquisition"} + arguments)) {
        return usage(parser.errorText());
    }
    if (parser.isSet(option_help)) {
        print(stdout, controlHelp());
        return kControlAnswered;
    }
    const QDir data_dir(parser.value(option_data_dir));

    if (mode == ControlMode::Control) {
        return control(parser.positionalArguments(), data_dir);
    }
    if (!parser.positionalArguments().isEmpty()) {
        return usage("mcp takes no argument but --data-dir");
    }
    // A call blocks on a connection of its own until it is answered
    // (callControl), and a tool may keep its answer for seconds (`wait`). A
    // client sends calls side by side, so each is made on a thread of its
    // own, and none waits behind another: the answers are written as they
    // come, which their ids tell apart. What a thread touches is its own,
    // each a copy made here, or the table of the tools, which does not
    // change.
    std::vector<std::unique_ptr<QThread>> calls;
    const QString directory = data_dir.absolutePath();
    mcp::Protocol protocol(controlServerInfo(),
                           controlToolList(),
                           [&calls, directory](const mcp::Tool &tool,
                                               const QJsonObject &called_with,
                                               const mcp::Protocol::Answer &answer) {
                               // Those that have answered are done with.
                               std::erase_if(calls, [](const std::unique_ptr<QThread> &call) {
                                   return call->isFinished() && call->wait();
                               });
                               calls.emplace_back(QThread::create(
                                   [directory, name = tool.name, called_with, answer] {
                                       answer(::answer(QDir(directory), name, called_with).called);
                                   }));
                               calls.back()->start();
                           });
    const int status = mcp::serveStandardIo(protocol);
    // The input has ended: the answers still owed are waited for.
    for (const std::unique_ptr<QThread> &call : calls) {
        call->wait();
    }
    return status;
}
