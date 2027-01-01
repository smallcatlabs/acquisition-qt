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
// 1. An action does what the window's own handler does. It is a public
//    function of MainWindow that the window's own handler calls too, so
//    what the handler refuses or adds is written once. No tool calls a
//    manager to act, and none triggers an entry of the window's menus by
//    its name: a tool that posts the shop or touches the POESESSID is added
//    only by a ruling (#930).
// 2. Places are selected in one way. Every tool that takes tabs or characters
//    takes the same argument, read by one function (placeselector.h): a new
//    way to select is one row of the table of place fields there, and every
//    tool has it. The tool that lists places has the argument's name,
//    `places`, and its rows have the argument's keys (#985). Items are
//    selected likewise, by the argument `items` of the tool of that name,
//    and both are read by one rule (rowselector.h, #995).
//
// A tool that looks never disturbs the window: not its search, its selection
// or its current tab. No answer holds a token, a session id or a line of the
// log.

// Every tool. ControlService::call switches on it, so a tool that is listed
// and not done does not compile.
enum class ControlToolId {
    Status,
    Places,
    Refresh,
    Check,
    Items,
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

// The type of an argument as a help prints it: its JSON Schema type, and of
// one that takes values of two types both, as `string or array`.
QString argumentType(const ControlArgument &argument);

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
inline bool isGiven(const QJsonValue &argument)
{
    return !argument.isUndefined() && !argument.isNull();
}

// The argument of a tool that answers rows, which says how many at most.
inline constexpr const char *kLimitArgument = "limit";

// The argument of a tool that answers rows, which says how many of them to
// pass over before the first one answered: the next rows of an answer whose
// `left_out` is not 0.
inline constexpr const char *kOffsetArgument = "offset";

// The argument of `refresh` that says to fetch the list of the stash tabs
// and the list of the characters and nothing else, with true. It stands in
// the place of `places`, which says whose items to fetch.
inline constexpr const char *kListsOnlyArgument = "lists_only";

// The argument of `status` and `refresh` that holds the answer: for at most
// that many seconds, until Acquisition is idle, which is when the stored
// items are loaded and no refresh runs. kLongestWait is under the time a
// client waits for an answer (CallControl), so a call that waits its longest
// is still answered.
inline constexpr const char *kWaitArgument = "wait";
inline constexpr int kLongestWait = 25;

// The argument of `check` that says what to write: true checks the places
// selected, false unchecks them. The selector's key of the same name
// (placeselector.h) says which places are meant.
inline constexpr const char *kCheckedArgument = "checked";

// The argument of `items` that selects items by what their rows say, as
// `places` selects places: one JSON object whose keys are the keys of an
// item's row, read by the one rule (rowselector.h). The keys are those of
// the rows ControlService answers, which has the columns of the window's
// item list.
inline constexpr const char *kItemsArgument = "items";

// The argument of a tool that answers rows, which says how much of each:
// without it a row is what is needed to go on, and `full`, its one value,
// adds what is long. What that is, a tool says in the argument's own words
// (kFullItems, kFullSearches), which its refusal says too.
inline constexpr const char *kDetailArgument = "detail";
inline constexpr const char *kFullDetail = "full";
inline constexpr const char *kFullItems
    = "each row of `items` the item's `text`, `legacy` and `influences`";
inline constexpr const char *kFullSearches
    = "each row of `searches` its `trade_link`, and `trade_link_notes` where the link leaves "
      "something out";

// How many rows `items` answers at most where the call gives no `limit`:
// fewer in full, since a row in full is several times a plain one.
inline constexpr int kRowsUnlessLimited = 100;
inline constexpr int kFullRowsUnlessLimited = 10;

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
QString searchRefused(const QString &why);

// The table.
const std::vector<ControlTool> &controlTools();

// The tool of that name; null where there is none.
const ControlTool *findControlTool(const QString &name);

// What `help` answers: the tool or the argument that `topic` names, in full,
// or without one the topics there are. A name that is a tool's and an
// argument's, as `places` and `items` are, is one topic: the tool, under
// which each of its arguments is said in full, as under every tool, and so
// that one. It reads the table and nothing else, so the application answers
// it and so do `acquisition control` and
// `acquisition mcp` themselves, where no Acquisition runs. Nothing for the
// one topic that is the running application's to say, kFiltersTopic: whoever
// is not the application asks it.
std::optional<mcp::Called> controlHelpAnswer(const QJsonObject &arguments);

// The table as the protocol lists it, and what the server says of itself.
std::vector<mcp::Tool> controlToolList();
mcp::Server controlServerInfo();
