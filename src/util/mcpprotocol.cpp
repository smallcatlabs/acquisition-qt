// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "util/mcpprotocol.h"

#include <QJsonDocument>
#include <QStringList>

#include <cstdio>
#include <iostream>
#include <mutex>
#include <string>

namespace mcp {

    namespace {

        constexpr const char *kModern = "2026-07-28";
        constexpr const char *kLegacy = "2025-11-25";
        constexpr const char *kVersionKey = "io.modelcontextprotocol/protocolVersion";
        constexpr const char *kCapabilitiesKey = "io.modelcontextprotocol/clientCapabilities";
        constexpr const char *kServerKey = "io.modelcontextprotocol/serverInfo";

        // JSON-RPC's own codes, and the one of the revision's that is used.
        constexpr int kParseError = -32700;
        constexpr int kInvalidRequest = -32600;
        constexpr int kMethodNotFound = -32601;
        constexpr int kInvalidParams = -32602;
        constexpr int kUnsupportedVersion = -32022;

        QJsonObject capabilities()
        {
            return {{"tools", QJsonObject()}};
        }

        // `id` undefined: the request's id could not be read.
        QJsonObject error(const QJsonValue &id,
                          int code,
                          const QString &text,
                          const QJsonValue &data = QJsonValue::Undefined)
        {
            QJsonObject error{{"code", code}, {"message", text}};
            if (!data.isUndefined()) {
                error.insert("data", data);
            }
            QJsonObject answer{{"jsonrpc", "2.0"}, {"error", error}};
            if (id.isString() || id.isDouble()) {
                answer.insert("id", id);
            }
            return answer;
        }

        // The schema lets no argument through that the tool does not have:
        // a call with one does nothing, and says which.
        std::optional<Called> unknownArgument(const Tool &tool, const QJsonObject &arguments)
        {
            if (tool.input_schema.value("additionalProperties") != QJsonValue(false)) {
                return std::nullopt;
            }
            const QStringList known = tool.input_schema.value("properties").toObject().keys();
            for (const QString &given : arguments.keys()) {
                if (!known.contains(given)) {
                    return text(QString("%1 has no argument `%2`: it takes %3")
                                    .arg(tool.name,
                                         given,
                                         known.isEmpty() ? "none" : "`" + known.join("`, `") + "`"),
                                true);
                }
            }
            return std::nullopt;
        }

        // The message that answers a request with a result. `server` is
        // what the server says of itself (Protocol::serverInfo).
        QJsonObject resultMessage(const QJsonValue &id,
                                  bool modern,
                                  const QJsonObject &server,
                                  QJsonObject body)
        {
            if (modern) {
                body.insert("resultType", "complete");
                body.insert("_meta", QJsonObject{{kServerKey, server}});
            }
            return {{"jsonrpc", "2.0"}, {"id", id}, {"result", body}};
        }

    } // namespace

    Called text(const QString &text, bool failed)
    {
        return {{QJsonObject{{"type", "text"}, {"text", text}}}, failed};
    }

    Protocol::Protocol(Server server, std::vector<Tool> tools, Call call)
        : m_server(std::move(server))
        , m_tools(std::move(tools))
        , m_call(std::move(call))
    {}

    void Protocol::message(const QByteArray &line, const Reply &reply)
    {
        if (const std::optional<QJsonObject> answer = read(line, reply)) {
            reply(*answer);
        }
    }

    std::optional<QJsonObject> Protocol::read(const QByteArray &line, const Reply &reply)
    {
        QJsonParseError parsed;
        const QJsonDocument document = QJsonDocument::fromJson(line, &parsed);
        if (parsed.error != QJsonParseError::NoError) {
            return error({}, kParseError, "Parse error: " + parsed.errorString());
        }
        if (!document.isObject()) {
            return error({}, kInvalidRequest, "Invalid Request: a message is one JSON object");
        }
        const QJsonObject request = document.object();
        const QJsonValue id = request.value("id");
        if (!request.value("method").isString()) {
            // A response is not a client's to send, and gets none.
            if (request.contains("result") || request.contains("error")) {
                return std::nullopt;
            }
            return error(id, kInvalidRequest, "Invalid Request: no method");
        }
        if (!request.contains("id")) {
            // A notification: notifications/initialized, a cancellation
            // of what is answered already. None is answered.
            return std::nullopt;
        }
        if (!id.isString() && !id.isDouble()) {
            return error({}, kInvalidRequest, "Invalid Request: the id is a string or a number");
        }
        if (request.value("jsonrpc").toString() != "2.0") {
            return error(id, kInvalidRequest, "Invalid Request: jsonrpc is \"2.0\"");
        }
        const QJsonValue given = request.value("params");
        if (!given.isUndefined() && !given.isObject()) {
            return error(id, kInvalidParams, "Invalid params: params is an object");
        }
        const QJsonObject params = given.toObject();
        const QString method = request.value("method").toString();

        if (method == "initialize") {
            return initialize(id, params);
        }
        // Which revision a request is of is its own to say; one that
        // does not say is of the revision before, if this Protocol was
        // opened that way.
        const QJsonObject meta = params.value("_meta").toObject();
        const bool modern = meta.contains(kVersionKey);
        if (modern) {
            const QJsonValue version = meta.value(kVersionKey);
            if (!version.isString()) {
                return error(id, kInvalidParams, "Invalid params: the protocol version is a string");
            }
            if (version.toString() != kModern) {
                return error(id,
                             kUnsupportedVersion,
                             "Unsupported protocol version",
                             QJsonObject{{"supported", QJsonArray{kModern, kLegacy}},
                                         {"requested", version}});
            }
            if (!meta.value(kCapabilitiesKey).isObject()) {
                return error(id,
                             kInvalidParams,
                             QString("Invalid params: _meta carries no %1").arg(kCapabilitiesKey));
            }
        } else if (!m_initialized) {
            return error(id,
                         kInvalidParams,
                         QString("Invalid params: _meta carries no %1. This server speaks %2, "
                                 "and %3 after an initialize request")
                             .arg(kVersionKey, kModern, kLegacy));
        }

        if (modern && (method == "server/discover")) {
            return result(id,
                          modern,
                          {{"supportedVersions", QJsonArray{kModern, kLegacy}},
                           {"capabilities", capabilities()},
                           {"instructions", m_server.instructions},
                           {"ttlMs", 0},
                           {"cacheScope", "public"}});
        }
        if (!modern && (method == "ping")) {
            return result(id, modern, {});
        }
        if (method == "tools/list") {
            if (params.contains("cursor")) {
                return error(id, kInvalidParams, "Invalid params: no such cursor");
            }
            QJsonObject listed{{"tools", listTools()}};
            if (modern) {
                // The list is this build's, and asking again costs
                // nothing here.
                listed.insert("ttlMs", 0);
                listed.insert("cacheScope", "public");
            }
            return result(id, modern, listed);
        }
        if (method == "tools/call") {
            if (!params.value("name").isString()) {
                return error(id, kInvalidParams, "Invalid params: tools/call names no tool");
            }
            const QJsonValue arguments = params.value("arguments");
            if (!arguments.isUndefined() && !arguments.isObject()) {
                return error(id, kInvalidParams, "Invalid params: arguments is an object");
            }
            const QString name = params.value("name").toString();
            for (const Tool &tool : m_tools) {
                if (name == tool.name) {
                    // What the call is answered with holds its own copy of
                    // all it reads: it can outlive this Protocol, and be
                    // called on another thread.
                    const Answer answer =
                        [reply, id, modern, server = serverInfo()](const Called &called) {
                            reply(resultMessage(id,
                                                modern,
                                                server,
                                                {{"content", called.content},
                                                 {"isError", called.failed}}));
                        };
                    if (const auto refused = unknownArgument(tool, arguments.toObject())) {
                        answer(*refused);
                    } else {
                        m_call(tool, arguments.toObject(), answer);
                    }
                    return std::nullopt;
                }
            }
            return error(id, kInvalidParams, "Unknown tool: " + name);
        }
        return error(id, kMethodNotFound, "Method not found: " + method);
    }

    QJsonArray Protocol::listTools() const
    {
        QJsonArray listed;
        for (const Tool &tool : m_tools) {
            QJsonObject entry{{"name", tool.name},
                              {"title", tool.title},
                              {"description", tool.description},
                              {"inputSchema", tool.input_schema}};
            if (tool.read_only) {
                entry.insert("annotations", QJsonObject{{"readOnlyHint", *tool.read_only}});
            }
            listed << entry;
        }
        return listed;
    }

    QJsonObject Protocol::serverInfo() const
    {
        return {{"name", m_server.name}, {"title", m_server.title}, {"version", m_server.version}};
    }

    // The handshake of the revision before. A server has one such revision,
    // so that is the one it answers with, whichever was asked for: the
    // client leaves if it cannot speak it.
    QJsonObject Protocol::initialize(const QJsonValue &id, const QJsonObject &params)
    {
        if (!params.value("protocolVersion").isString()) {
            return error(id, kInvalidParams, "Invalid params: initialize names no protocolVersion");
        }
        m_initialized = true;
        return result(id,
                      false,
                      {{"protocolVersion", kLegacy},
                       {"capabilities", capabilities()},
                       {"serverInfo", serverInfo()},
                       {"instructions", m_server.instructions}});
    }

    QJsonObject Protocol::result(const QJsonValue &id, bool modern, const QJsonObject &body) const
    {
        return resultMessage(id, modern, serverInfo(), body);
    }

    QByteArray line(const QJsonObject &message)
    {
        // Compact: a message is one line.
        return QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    }

    QJsonObject callRequest(const QString &tool, const QJsonObject &arguments)
    {
        const QJsonObject meta{{kVersionKey, kModern}, {kCapabilitiesKey, QJsonObject()}};
        return {{"jsonrpc", "2.0"},
                {"id", 1},
                {"method", "tools/call"},
                {"params", QJsonObject{{"name", tool}, {"arguments", arguments}, {"_meta", meta}}}};
    }

    std::expected<Called, QString> readCallAnswer(const QByteArray &line)
    {
        const QJsonDocument document = QJsonDocument::fromJson(line);
        if (!document.isObject()) {
            return std::unexpected("the answer is no message");
        }
        const QJsonObject answer = document.object();
        if (answer.contains("error")) {
            const QString text = answer.value("error").toObject().value("message").toString();
            return std::unexpected(text.isEmpty() ? "the answer is an error that says nothing"
                                                  : text);
        }
        const QJsonObject result = answer.value("result").toObject();
        if (!result.value("content").isArray()) {
            return std::unexpected("the answer holds no content");
        }
        return Called{result.value("content").toArray(), result.value("isError").toBool()};
    }

    int serveStandardIo(Protocol &protocol)
    {
        // It holds nothing of this function: an answer may come after the
        // input has ended.
        const Protocol::Reply reply = [](const QJsonObject &answer) {
            static std::mutex one_at_a_time;
            const QByteArray bytes = line(answer);
            const std::lock_guard writing(one_at_a_time);
            std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
            std::fflush(stdout);
        };
        std::string line;
        while (std::getline(std::cin, line)) {
            if (!line.empty() && (line.back() == '\r')) {
                line.pop_back();
            }
            if (line.empty()) {
                continue;
            }
            protocol.message(QByteArray::fromStdString(line), reply);
        }
        return 0;
    }

} // namespace mcp
