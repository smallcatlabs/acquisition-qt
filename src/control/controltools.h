// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

#include "util/mcpprotocol.h"

// The control (#930): tools by which a command line or an agent's client
// looks at and drives the Acquisition that is running, over a local socket
// the application listens on while the user allows it. This file is the
// tools, as both ends know them: the running application, which does them
// (ControlService), and `acquisition control` and `acquisition mcp`
// (controlclient.h), which list them without it.
//
// Two rules stand for every tool (ruled in #930):
//
// 1. An action does what the window's own handler does. Without arguments it
//    is a named QAction of the window, triggered by name. With arguments it is
//    a public function of MainWindow that takes them and that the window's
//    own handler calls too, so what the handler refuses or adds is written
//    once. No tool calls a manager to act.
// 2. Places are selected in one way. Every tool that takes tabs or characters
//    takes the same argument, read by one function (placeselector.h): a new
//    way to select is one key there, and every tool has it.
//
// A tool that looks never disturbs the window: not its search, its selection
// or its current tab. No answer holds a token, a session id or a line of the
// log.

// Every tool. ControlService::call switches on it, so a tool that is listed
// and not done does not compile.
enum class ControlToolId {
    Status,
    Tabs,
    Menu,
    Refresh,
    Check,
    Items,
    Show,
    Searches,
    OpenSearch,
    CloseSearch,
    Help
};

enum class ControlKind {
    Look, // reads, and changes nothing
    Act,  // does something a user could do in the window
    // Acts on the window's search tabs: makes one, changes one or closes
    // one. Such a tool is refused while the user has a dialog or a menu
    // open (ControlService::call), so a tool that is added for the search
    // tabs is of this kind.
    ActOnSearchTabs,
};

// What is said of a tool and of an argument is said twice, shortly and in
// full. An agent's client sends the list of the tools with every request of
// a session, whether a tool is called or not, so the list holds what a call
// needs: what the tool does, what it changes, and what it takes. The rest is
// the tool `help`, asked for when it is wanted: every key of an answer, and
// every case. What a caller must know before it acts (that a refresh can
// post the forum shop) is in the short text too, never in `help` alone.
struct ControlArgument
{
    const char *name;
    // The JSON Schema of the argument, as the list has it: its type, and in
    // a sentence or two what it means.
    QJsonObject schema;
    // A call without it is refused. The tool's schema lists it as required
    // and the command line's help says so, so that a client knows before it
    // calls; the tool refuses all the same, in its own sentence.
    bool required = false;
    // What `help` says of it. Empty where the schema's description is all
    // there is to say.
    QString detail = {};
};

// One tool: `tools/list`, the command line's help, `help` and the refusals
// are printed from this.
struct ControlTool
{
    ControlToolId id;
    const char *name;
    const char *title;
    // For the list of the tools.
    QString summary;
    // For `help`: everything.
    QString description;
    std::vector<ControlArgument> arguments;
    ControlKind kind;
};

// Whether a call gives an argument, or a key of one. Some clients write
// `null` for what they leave out, so a null is as if it were not there.
inline bool IsGiven(const QJsonValue &argument)
{
    return !argument.isUndefined() && !argument.isNull();
}

// The argument of a tool that answers rows, which says how many at most.
inline constexpr const char *kLimitArgument = "limit";

// The actions of the window that the tool `menu` serves (rule 1), by their
// object names (src/ui/mainwindow.ui), in the order of the menu. This is the
// one list: the tool lists these and triggers these and no other, so serving
// another entry of the window's menus is adding its name here. An entry of
// the shop or of the POESESSID is added only by a ruling (#930).
const QStringList &ControlMenuActions();

// The argument of `menu` that names the action to trigger.
inline constexpr const char *kActionArgument = "action";

// The argument of `refresh` that says to fetch the list of the stash tabs
// and the list of the characters and nothing else, with true. It stands in
// the place of `places`, which says whose items to fetch.
inline constexpr const char *kListsOnlyArgument = "lists_only";

// The argument of `check` that says what to write: true checks the places
// selected, false unchecks them. The selector's key of the same name
// (placeselector.h) says which places are meant.
inline constexpr const char *kCheckedArgument = "checked";

// The argument of `show` that names the item, by its id.
inline constexpr const char *kIdArgument = "id";

// The argument of a tool that takes a search, which says what the items must
// match, and its keys, of which a call gives one: the filters of a search in
// the form Acquisition stores one in (searchjson.h), a search link of the
// trade site, or the name of one of the window's search tabs. `off` goes
// with the filters, and lists the groups of them that are switched off.
// ControlService reads it (setSearch), with the window, which has the
// filters, what a link is read with and the search tabs. `items` runs the
// search for the call alone; `open_search` puts it on a search tab.
inline constexpr const char *kSearchArgument = "search";
inline constexpr const char *kFiltersKey = "filters";
inline constexpr const char *kOffKey = "off";
inline constexpr const char *kTradeKey = "trade";
inline constexpr const char *kTabKey = "tab";

// The argument of `open_search` and `close_search` that names the search
// tab: its name as `searches` lists it, which is the tab's label in the
// window without the count behind it.
inline constexpr const char *kNameArgument = "name";

// The argument of `help` that names what to say in full: a tool or an
// argument, by its name, or kFiltersTopic.
inline constexpr const char *kTopicArgument = "topic";

// The topic of `help` that the table of the tools does not hold: every
// filter a search can ask, and how each is written (`filters` of `search`).
// It is printed from the filters of the running application, whose game data
// has the choices of the Type list, so the application says it
// (ControlService) and no one else can.
inline constexpr const char *kFiltersTopic = "filters";

// Why an argument `search` is refused, and the keys there are.
QString SearchRefused(const QString &why);

// The table.
const std::vector<ControlTool> &ControlTools();

// The tool of that name; null where there is none.
const ControlTool *FindControlTool(const QString &name);

// What `help` answers: the tool or the argument that `topic` names, in full,
// or without one the topics there are. It reads the table and nothing else,
// so the application answers it and so do `acquisition control` and
// `acquisition mcp` themselves, where no Acquisition runs. Nothing for the
// one topic that is the running application's to say, kFiltersTopic: whoever
// is not the application asks it.
std::optional<mcp::Called> ControlHelpAnswer(const QJsonObject &arguments);

// The table as the protocol lists it, and what the server says of itself.
std::vector<mcp::Tool> ControlToolList();
mcp::Server ControlServerInfo();
