// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controltools.h"

#include "version_defines.h"

const std::vector<ControlTool> &ControlTools()
{
    static const std::vector<ControlTool> table{
        {ControlToolId::Status,
         "status",
         "Acquisition's status",
         "Says who is logged in to the running Acquisition (account, realm, league), what its "
         "status bar says, whether a refresh of the stash tabs and characters is running, and how "
         "the last one of this run ended: `clean`, `completed, <n> skipped`, `failed`, or `none` "
         "when there was none. The answer is one JSON object. Call it first, and again to follow "
         "a refresh.",
         {},
         ControlKind::Look},
    };
    return table;
}

const ControlTool *FindControlTool(const QString &name)
{
    for (const ControlTool &tool : ControlTools()) {
        if (name == tool.name) {
            return &tool;
        }
    }
    return nullptr;
}

std::vector<mcp::Tool> ControlToolList()
{
    std::vector<mcp::Tool> listed;
    for (const ControlTool &tool : ControlTools()) {
        QJsonObject schema{{"type", "object"}, {"additionalProperties", false}};
        QJsonObject properties;
        for (const ControlArgument &argument : tool.arguments) {
            properties.insert(argument.name, argument.schema);
        }
        if (!properties.isEmpty()) {
            schema.insert("properties", properties);
        }
        listed.push_back(
            {tool.name, tool.title, tool.description, schema, tool.kind == ControlKind::Look});
    }
    return listed;
}

mcp::Server ControlServerInfo()
{
    return {"acquisition",
            "Acquisition",
            APP_VERSION_STRING,
            "Looks at and drives Acquisition, a desktop application for Path of Exile stash and "
            "forum-shop management, as it runs on this computer with its user logged in. The "
            "tools answer only while Acquisition is running, somebody is logged in to it, and "
            "its menu entry Settings > Allow local control is switched on; otherwise each call "
            "says so. A tool that looks changes nothing in the window. A tool that acts does "
            "what the window's own menu does, and the user sees it happen. Begin with status."};
}
