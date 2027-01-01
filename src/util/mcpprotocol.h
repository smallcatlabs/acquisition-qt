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
// read and dropped: a call that answers later (Protocol::Call) is not stopped
// by it.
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
    Called text(const QString &text, bool failed = false);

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
        // What a call is answered with, once: before the call returns, or
        // later, while other messages are read and answered. It holds
        // nothing of the Protocol, so it may be called after the Protocol is
        // gone, and on another thread where the Reply it was read with may
        // be. One that is dropped uncalled leaves its call unanswered.
        using Answer = std::function<void(const Called &called)>;

        // Does a call of one of the tools, whose arguments have passed the
        // check above.
        using Call
            = std::function<void(const Tool &tool, const QJsonObject &arguments, Answer answer)>;

        // Takes the message that answers one.
        using Reply = std::function<void(const QJsonObject &answer)>;

        Protocol(Server server, std::vector<Tool> tools, Call call);

        // One message in. `reply` is given the message that answers it:
        // once, and before this returns unless the message calls a tool,
        // whose Call answers when it will; never for a message that is not
        // to be answered. The answers of two calls can so come in either
        // order, and the id each carries says which it is.
        void message(const QByteArray &line, const Reply &reply);

    private:
        // The message that answers `line` at once, if there is one. A call
        // of a tool has none: it is answered through `reply`.
        std::optional<QJsonObject> read(const QByteArray &line, const Reply &reply);
        QJsonArray listTools() const;
        QJsonObject serverInfo() const;
        QJsonObject initialize(const QJsonValue &id, const QJsonObject &params);
        QJsonObject result(const QJsonValue &id, bool modern, const QJsonObject &body) const;

        const Server m_server;
        const std::vector<Tool> m_tools;
        const Call m_call;
        bool m_initialized = false; // opened with `initialize`: the revision before
    };

    // A message as the line it is sent as, the newline included.
    QByteArray line(const QJsonObject &message);

    // The request that calls a tool, of the revision the Protocol speaks, for
    // a client of one (the control's command line).
    QJsonObject callRequest(const QString &tool, const QJsonObject &arguments);

    // What the line that answers a CallRequest holds: what the tool answered,
    // or why there is none (the line is no message, or the message is an
    // error of the protocol, whose text it then is).
    std::expected<Called, QString> readCallAnswer(const QByteArray &line);

    // Serves standard input and output until the input ends: a message a
    // line, and nothing else on standard output. Returns the exit status.
    // An answer is written whole, one at a time, on whichever thread it
    // comes, and also after this has returned: a Call that answers later
    // waits for its own answers before the process ends.
    int serveStandardIo(Protocol &protocol);

} // namespace mcp
