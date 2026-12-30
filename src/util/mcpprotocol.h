// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

#include <expected>
#include <functional>
#include <optional>
#include <vector>

// The Model Context Protocol, revision 2026-07-28, for a server that offers
// tools and nothing else: one JSON-RPC message a line. Of the revision, what
// such a server needs: server/discover, tools/list, tools/call, the protocol
// version and the client's capabilities read from every request's _meta, and
// the errors. The revision keeps no state for a connection, so every call
// says what it means.
//
// A client that opens with `initialize` is of the revision before,
// 2025-11-25, and is answered as that one says for as long as the Protocol
// lives: initialize, notifications/initialized, ping, and the same two tool
// methods without the _meta.
//
// Left out, of both: resources, prompts, completion, subscriptions and
// list-changed notifications (a list of tools never changes), progress,
// multi round-trip requests, tasks and the other extensions, structured
// content and output schemas, icons, pagination (the tools are one page), and
// the Streamable HTTP transport with its authorization. A cancellation is
// read and dropped: a request is answered before the next message is read.
//
// Two programs speak it: the sandbox driver (tests/acq_drive.cpp), and the
// application's control (src/control, #930) on its local socket and as
// `acquisition mcp`.
namespace mcp {

    // What a tool answers. `failed`: the tool could not do what was asked,
    // and the text says why, for the model to read and try again.
    struct Called
    {
        QJsonArray content;
        bool failed = false;
    };

    // An answer of one text.
    Called Text(const QString &text, bool failed = false);

    // A tool as tools/list gives it.
    struct Tool
    {
        QString name;
        QString title;
        QString description;
        // The JSON Schema of the arguments. Where it has `additionalProperties:
        // false`, a call with an argument that is not among its `properties`
        // is refused before the tool is called.
        QJsonObject input_schema;
        // Whether the tool only looks, as the annotation `readOnlyHint`; none
        // says nothing of it.
        std::optional<bool> read_only = {};
        // Of a tool that does not only look: whether what it does can take
        // something away for good, as the annotation `destructiveHint`; none
        // says nothing of it, which the protocol reads as that it can.
        std::optional<bool> destructive = {};
    };

    // What the server says of itself.
    struct Server
    {
        QString name;
        QString title;
        QString version;
        QString instructions;
    };

    class Protocol
    {
    public:
        // Does a call of one of the tools, whose arguments have passed the
        // check above.
        using Call = std::function<Called(const Tool &tool, const QJsonObject &arguments)>;

        Protocol(Server server, std::vector<Tool> tools, Call call);

        // One message in: the message that answers it, if it is to be
        // answered.
        std::optional<QJsonObject> message(const QByteArray &line);

    private:
        QJsonArray listTools() const;
        QJsonObject serverInfo() const;
        QJsonObject initialize(const QJsonValue &id, const QJsonObject &params);
        QJsonObject result(const QJsonValue &id, bool modern, QJsonObject body) const;

        const Server m_server;
        const std::vector<Tool> m_tools;
        const Call m_call;
        bool m_initialized = false; // opened with `initialize`: the revision before
    };

    // A message as the line it is sent as, the newline included.
    QByteArray Line(const QJsonObject &message);

    // The request that calls a tool, of the revision the Protocol speaks, for
    // a client of one (the control's command line).
    QJsonObject CallRequest(const QString &tool, const QJsonObject &arguments);

    // What the line that answers a CallRequest holds: what the tool answered,
    // or why there is none (the line is no message, or the message is an
    // error of the protocol, whose text it then is).
    std::expected<Called, QString> ReadCallAnswer(const QByteArray &line);

    // Serves standard input and output until the input ends: a message a
    // line, and nothing else on standard output. Returns the exit status.
    int ServeStandardIo(Protocol &protocol);

} // namespace mcp
