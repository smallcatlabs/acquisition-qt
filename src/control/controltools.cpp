// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controltools.h"

#include "control/placeselector.h"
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
        {ControlToolId::Tabs,
         "tabs",
         "Stash tabs and characters",
         "Lists the stash tabs and characters of the league that Acquisition knows, or those "
         "`places` selects. The answer is one JSON object. `matched` counts the places selected. "
         "`places` has a row for each, the tabs by their position in the stash and then the "
         "characters by name. A row has its `id`, which means this place alone in the argument "
         "`places` of any tool; its `name`; its `type`, "
         "a stash tab's as the game names it or `Character`; the `folder` it is in, if any; "
         "whether a refresh of the checked tabs fetches it (`checked`); whether it is `locked`, "
         "which is always refreshed, whatever its checkbox says, because it or an item in it has "
         "a price; and how many `items` of it Acquisition holds. `left_out` says how many rows "
         "`limit` kept back. `matched_nothing` holds the names, types and ids asked for that no "
         "place has.",
         {PlacesArgument(),
          {kLimitArgument,
           {{"type", "integer"},
            {"minimum", 0},
            {"description",
             "The most rows answered: 100 without it. `matched` counts every place selected "
             "all the same."}}}},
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
