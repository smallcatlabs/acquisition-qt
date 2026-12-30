// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controltools.h"

#include <QJsonArray>

#include <array>

#include "control/placeselector.h"
#include "version_defines.h"

const QStringList &ControlMenuActions()
{
    static const QStringList served{
        "actionFetchTabsList",
        "actionRefreshCheckedTabs",
        "actionRefreshAllTabs",
    };
    return served;
}

namespace {

    // The argument of a tool that answers rows, which says how many at most.
    ControlArgument LimitArgument()
    {
        return {kLimitArgument,
                {{"type", "integer"},
                 {"minimum", 0},
                 {"description",
                  "The most rows answered: 100 without it, and 0 answers the counts alone. It "
                  "limits the answer, never what a tool acts on."}},
                false,
                "The most rows answered: 100 without it. `matched` counts every row there is "
                "to answer all the same, so 0 answers the count alone. It limits the answer "
                "only: a tool that acts does so on every place selected, whatever the limit. "
                "`tabs` with the same `places` says what a selection means and changes "
                "nothing."};
    }

    // The places of a tool that acts on them (placeselector.h). An act is
    // told what it acts on, so its `places` is required, and every place is
    // said on purpose, as {}. `refresh` is told so too, and refuses a call
    // that says neither `places` nor `lists_only`: the list of the tools
    // cannot call an argument required that one call leaves out.
    ControlArgument PlacesToActOn()
    {
        ControlArgument places = PlacesArgument();
        places.required = true;
        return places;
    }

    // A key of the argument `search`: what it takes, in a few words for a
    // refusal and in full for the argument's description, and the JSON
    // Schema of its value.
    struct SearchKey
    {
        const char *name;
        const char *takes;
        const char *description;
        QJsonObject schema;
    };

    // The keys of which a call gives one.
    const std::array<SearchKey, 3> &SearchKeys()
    {
        static const std::array keys{
            SearchKey{kFiltersKey,
                      "what each filter of the search form asks, under the filter's id, as "
                      "{\"misc_filters.ilvl\": {\"min\": 75}}: `help` with the topic `filters` "
                      "lists the filters",
                      "what each filter of Acquisition's search form asks, in the form "
                      "Acquisition stores a search in: a JSON object with a key for each filter "
                      "that asks something, which is the filter's id, and under it the filter's "
                      "state, as in {\"misc_filters.ilvl\": {\"min\": 75}, "
                      "\"acquisition.priced\": {\"choice\": false}, \"acquisition.stats\": "
                      "{\"groups\": [{\"type\": \"and\", \"rows\": [{\"mod\": \"+#% to Cold "
                      "Resistance\", \"min\": 30}]}]}}. An item matches when it matches every "
                      "filter. It says what a trade link cannot (whether an item has a price, "
                      "the tab it is in, whether it is legacy), names a modifier by the game's "
                      "text, and is read in a session of Path of Exile 2 as in one of Path of "
                      "Exile 1. Beside it, and only with it, `off` lists the groups of filters "
                      "that are switched off and so ask nothing, as the check box of a group "
                      "in the search form does: {\"filters\": {...}, \"off\": [\"weapon\"]}. "
                      "A search that is not read whole is refused, and the sentence names what "
                      "there is: for an id that no filter has, the filters; for a state that "
                      "is not of the filter's kind, how one is written; for a choice a list "
                      "does not have, its choices; for a modifier that no item and no game "
                      "data has, the nearest names. It is refused until the game data has "
                      "loaded. `help` with the topic `filters` says how a filter of each kind "
                      "is written, and lists every filter with its id, its kind and its "
                      "choices. `searches` answers the filters of each search tab of the "
                      "window in this form, which are examples of it",
                      {{"type", "object"}}},
            SearchKey{kTradeKey,
                      "a search link of the Path of Exile 1 trade site, or the id at its end",
                      "a search link of the Path of Exile 1 trade site, "
                      "https://www.pathofexile.com/trade/search/<league>/<id>, or only the id "
                      "at its end. The id holds the whole search, so nothing is asked of the "
                      "site, and the league and the realm of the link are not read. The site's "
                      "older, short links hold no search and are refused. What the link asks "
                      "and this search does not, the answer's `notes` say. A search written as "
                      "the site's API takes one, as the `query` of an object, is read as that "
                      "`query`. A search with a key that nothing here reads is refused, and the "
                      "sentence names the key and shows how a search is written: the site "
                      "writes no such key, and without it the search would be another than the "
                      "one written",
                      {{"type", "string"}}},
            SearchKey{kTabKey,
                      "the name of one of the window's search tabs",
                      "the `name` of one of the search tabs of Acquisition's window, as "
                      "`searches` lists them: the filters of that tab as they are now. A name "
                      "that two tabs have is refused, since nothing says which is meant. The "
                      "window takes an edit of its search form after a short pause, and "
                      "nothing here hurries it: an edit made a moment ago may not be in the "
                      "tab's filters yet",
                      {{"type", "string"}}},
        };
        return keys;
    }

    // The argument of `items` that says what the items must match.
    ControlArgument SearchArgument()
    {
        QString detail = "What the items must match, as one JSON object with one of these keys.";
        QStringList keys;
        QJsonObject properties;
        for (const SearchKey &key : SearchKeys()) {
            detail += QString(" `%1`: %2.").arg(key.name, key.description);
            keys << QString("`%1`, %2").arg(key.name, key.takes);
            properties.insert(key.name, key.schema);
        }
        properties.insert(kOffKey,
                          QJsonObject{{"type", "array"},
                                      {"items", QJsonObject{{"type", "string"}}}});
        detail += " `items` runs the search for the call alone, on the filters of "
                  "Acquisition's search form: no search tab of the window is added, changed or "
                  "shown, and without the argument, or with {}, every item matches. "
                  "`open_search` puts the search on a search tab of the window and must be "
                  "given it: {} is a search that asks nothing.";
        return {kSearchArgument,
                {{"type", "object"},
                 {"description",
                  QString("What the items must match, as one JSON object with one key: %1. "
                          "With `filters` goes `off`, the groups of filters that are switched "
                          "off. A search that is not read whole is refused. The search is run "
                          "for this call alone, and no search tab of the window changes. `help` "
                          "with the topic `search` says more.")
                      .arg(keys.join("; or "))},
                 {"properties", properties},
                 {"additionalProperties", false}},
                false,
                detail};
    }

    // The argument that names a search tab of the window, which a tool that
    // changes one must be given. `listed` is what the list of the tools
    // says of it, which is the tool's own sentence.
    ControlArgument NameArgument(const char *listed)
    {
        return {kNameArgument,
                {{"type", "string"}, {"description", listed}},
                true,
                "The name of a search tab of Acquisition's window, as `searches` lists it "
                "and as the tab's label says before the count: exact, capitals included. Two "
                "tabs can have one name, and the name is then refused, here as for `tab` of "
                "`search`. `open_search` makes a new tab for a name that no tab has; "
                "`close_search` refuses such a name."};
    }

    // The search of `open_search`: the same argument, which the tool must
    // be given. The list of the tools says a search once, for `items`, and
    // shortly here.
    ControlArgument SearchToOpen()
    {
        ControlArgument search = SearchArgument();
        search.required = true;
        const QString listed
            = QString("What the tab is to ask, as `%1` of `items` takes it: one of `%2` (with "
                      "`%3`), `%4`, or `%5`, which copies another tab's. Required: {} asks "
                      "nothing.")
                  .arg(kSearchArgument, kFiltersKey, kOffKey, kTradeKey, kTabKey);
        search.schema.insert("description", listed);
        return search;
    }

} // namespace

QString SearchRefused(const QString &why)
{
    QStringList keys;
    for (const SearchKey &key : SearchKeys()) {
        keys << QString("`%1` (%2)").arg(key.name, key.takes);
    }
    return QString("%1: search takes one of %2").arg(why, keys.join(", "));
}

const std::vector<ControlTool> &ControlTools()
{
    static const std::vector<ControlTool> table{
        {ControlToolId::Status,
         "status",
         "Acquisition's status",
         "Says who is logged in (account, realm, league), what the status bar says, whether "
         "the stored items are loaded (`items_loaded`), whether a refresh runs and how the last "
         "one ended, and whether a clean refresh posts the user's forum shop "
         "(`automatic_shop_update`). Call it first, and again to follow a refresh.",
         "Says who is logged in to the running Acquisition (account, realm, league), what its "
         "status bar says, whether a refresh of the stash tabs and characters is running, and how "
         "the last one of this run ended: `clean`, `completed, <n> skipped`, `failed`, or `none` "
         "when there was none. `items_loaded` is false while Acquisition, after its start, still "
         "reads the stash tabs, characters and items it stored: until it is true `tabs` and "
         "`items` list nothing and `refresh` is refused, so wait for it and ask again. "
         "`automatic_shop_update` says whether the user has the automatic "
         "shop update switched on: while it is true, every refresh that ends clean posts the "
         "user's forum shop if it has changed, also a refresh that a tool starts. A session "
         "without a forum shop (Path of Exile 2) has no such key. The answer is one JSON "
         "object. Call it first, and again to follow a refresh.",
         {},
         ControlKind::Look},
        {ControlToolId::Tabs,
         "tabs",
         "Stash tabs and characters",
         "Lists the stash tabs and characters of the league that Acquisition knows, or those "
         "`places` selects, a row for each: its `id`, `name`, `type` and `folder`, whether a "
         "refresh of the checked tabs fetches it (`checked`, `locked`), and how many `items` "
         "of it are held. It fetches nothing.",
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
         {PlacesArgument(), LimitArgument()},
         ControlKind::Look},
        {ControlToolId::Menu,
         "menu",
         "Entries of the window's menus",
         QString("Triggers an entry of the menus of Acquisition's window, as a click on it "
                 "does: `%1`. Without `action` it lists them, with whether each is enabled. It "
                 "answers at once, and `status` says what follows. The user sees what the entry "
                 "does, and a dialog it opens is the user's to answer. A refresh that ends clean "
                 "posts the user's forum shop if it has changed, where `status` says "
                 "`automatic_shop_update` is true.")
             .arg(ControlMenuActions().join("`, `")),
         QString(
             "Triggers an entry of the menus of Acquisition's window, as a click on it does, or "
             "lists the entries it serves, which are `%1` and no other. Without `action` the "
             "answer is one JSON object whose `actions` has a row for each entry served: its "
             "`name`, which is what `action` takes; its `text` in the menu; whether it is "
             "`enabled`; and, for an entry that can be ticked, whether it is `checked`. With "
             "`action` that entry is triggered and the answer says so at once, before the entry "
             "has done anything: call `status` to follow what it does. An entry that is not "
             "enabled is refused. The user sees what the entry does, and where it asks or says "
             "something, its dialog opens in front of the user: the tool cannot see or answer "
             "it. While a refresh runs the entries that start one are not enabled: `status` "
             "says whether one runs. A "
             "refresh started here ends as one started in the window does, the automatic shop "
             "update included: where `status` says `automatic_shop_update` is true, a refresh "
             "that ends clean posts the user's forum shop if it has changed.")
             .arg(ControlMenuActions().join("`, `")),
         {{kActionArgument,
           {{"type", "string"},
            {"enum", QJsonArray::fromStringList(ControlMenuActions())},
            {"description",
             "The entry to trigger, by its `name` in the list. Without it nothing is triggered "
             "and the entries are listed."}}}},
         ControlKind::Act},
        {ControlToolId::Refresh,
         "refresh",
         "Refresh stash tabs and characters",
         "Fetches the stash tabs and characters `places` selects from the game again; {} means "
         "every one, new ones included. With `lists_only` in place of `places` it fetches the "
         "lists of them alone: new ones come to be known, and no items. It answers at once with "
         "`refresh_running` "
         "and the rows of the places, and `status` says how the refresh ends. It is refused "
         "while a refresh runs. A refresh that ends clean posts the user's forum shop if it has "
         "changed, where `status` says `automatic_shop_update` is true.",
         "Refreshes the stash tabs and characters `places` selects: Acquisition fetches them "
         "from the game again, as Refresh Selected in its window does for the rows selected "
         "there. A call gives `places`, where {} means every stash tab and character, or "
         "`lists_only`, and is refused with neither and with both. With {} for `places` it "
         "does what Tabs > Refresh all tabs in the window does: it fetches the list of the "
         "stash tabs and the list of the characters, and the items of every place they name, "
         "also of a stash tab or a character that is new in the game and that Acquisition did "
         "not know. A `places` with a key selects among the places Acquisition knows, which "
         "`tabs` lists, and a refresh of those fetches the items of no other: a place that is "
         "new is not among them until {} or `lists_only` has fetched the lists. With `lists_only` "
         "true it "
         "fetches the list of the stash tabs and the list of the characters and nothing else, as "
         "Tabs > Fetch tabs list in the window does: a stash tab or a character that is new in "
         "the game comes to be known, and `tabs` lists it afterwards; what a row of `tabs` says "
         "of a place from the lists, such as its name and its folder, is brought up to date; and "
         "no place's items are fetched. The answer is "
         "one JSON object and comes at once, before anything is fetched. `refresh_running` says "
         "whether a refresh runs now, as the same key of `status` does: true where the tool "
         "has started one. `matched`, `places`, `left_out` and `matched_nothing` say of which "
         "places, as `tabs` answers them, each row as it was before the refresh, so a place "
         "that is new has no row; with `lists_only` the answer has none of the four. Call `status` "
         "to follow the refresh and to see how it ended: fetching the lists alone is a refresh "
         "there too. Where the keys of `places` select nothing, "
         "nothing is started and `refresh_running` is false. Where places are selected and "
         "`refresh_running` is false all the same, none will end: Acquisition started none, as "
         "for a stash tab that the game no longer lists, or the refresh failed at once, and "
         "`status` says which in its `status` and `last_refresh`. While a refresh is running "
         "none is started and the call is refused, and so it is while Acquisition still loads "
         "what it stored, until `items_loaded` of `status` is true: no refresh is kept for "
         "later. A refresh started here ends as one started in the window does, "
         "the automatic shop update included: where `status` says `automatic_shop_update` is "
         "true, a refresh that ends clean posts the user's forum shop if it has changed.",
         {PlacesArgument(),
          {kListsOnlyArgument,
           {{"type", "boolean"},
            {"description",
             "True fetches the list of the stash tabs and the list of the characters, and no "
             "items. `places` is refused with it."}},
           false,
           "True fetches the list of the stash tabs and the list of the characters from the "
           "game and nothing else, as Tabs > Fetch tabs list in Acquisition's window does. It "
           "is how a stash tab or a character that is new in the game comes to be known, and "
           "how what the lists say of a place, such as its name and its folder, is brought up "
           "to date without its items being fetched. `places` says whose items to fetch, and "
           "here none are: a call that gives both is refused, also with {} for `places`. False "
           "is as a call without the argument."},
          LimitArgument()},
         ControlKind::Act},
        {ControlToolId::Check,
         "check",
         "Check or uncheck stash tabs and characters",
         "Checks or unchecks the refresh checkbox of the stash tabs and characters `places` "
         "selects, and answers their rows as `tabs` does. `places` and `checked` are required. "
         "A refresh of the checked tabs fetches the places that are checked. It fetches "
         "nothing itself.",
         "Checks or unchecks the refresh checkbox of the stash tabs and characters `places` "
         "selects, as Check Selected and Uncheck Selected in Acquisition's window do for the "
         "rows selected there. A refresh of the checked tabs, which is the entry "
         "`actionRefreshCheckedTabs` of `menu` and the window's automatic refresh, fetches the "
         "places that are checked and no other. `places` and `checked` are both required: {} "
         "for `places` means every stash tab and character. The answer is what `tabs` answers "
         "for the same places once they are written. A place that is `locked` is always "
         "refreshed, because it or an item in it has a price: it stays `checked` whatever is "
         "asked, and its row says so. Nothing is fetched.",
         {PlacesToActOn(),
          {kCheckedArgument,
           {{"type", "boolean"},
            {"description",
             "What to write: true checks the places selected, false unchecks them. The key "
             "`checked` of `places` is another thing: it says which places are meant."}},
           true},
          LimitArgument()},
         ControlKind::Act},
        {ControlToolId::Items,
         "items",
         "Items of stash tabs and characters",
         "Lists the items Acquisition holds in the league: all of them, those in the places "
         "`places` selects, those that match `search`, or with both those that match in the "
         "places. `matched` counts them, and `items` has a row for each, up to `limit`: the "
         "item's `id`, which `show` takes; its `place` and `place_id`; what each column of "
         "the window's item list says of it, under the column's heading (`Name`, `Price`, "
         "`ilvl`, ...); and where its price comes from (`price_from`). A price is a text such "
         "as `b/o 5 chaos`, and nothing converts or orders prices. The items are those of the "
         "last refresh: it fetches nothing.",
         "Lists the items Acquisition holds in the league: all of them, or those in the stash "
         "tabs and characters `places` selects, or those that match what `search` asks, or "
         "with both those that match in the places selected. The answer is one JSON object. "
         "`matched` counts the items. `items` has a row for each, place after place in the "
         "order `tabs` lists the "
         "places. A row has the item's `id`, which is what `show` takes; the game gives some "
         "items none (a skill that an item grants, in Path of Exile 2), and such a row has no "
         "`id` and `show` cannot show the item. A row also has the `place` the item "
         "is in, by its name, and `place_id`, which means that place alone in `places`; and "
         "what each column of the item list in Acquisition's window says of the item, under "
         "the column's heading there: `Name`, `Price` (the price in force, as a text: `b/o 5 "
         "chaos` asks that much and takes offers, `price 5 chaos` is a fixed price, `no price` "
         "lists the item without one, and `[ignore]` keeps it out of the shop; the amounts are "
         "in the currency named and no tool converts or orders them), `Q` (quality), `Stack`, "
         "`Corr` (corrupted), `Mast` (crafted), `Ench` (enchanted), `PD`, `ED` and `CD` "
         "(physical, elemental and chaos damage), `APS`, `DPS`, `pDPS`, `eDPS`, `cDPS`, `Crit`, "
         "`Ar`, `Ev`, `ES`, `B` (block), `Lvl` (a gem's level) and `ilvl`. A column that says "
         "nothing of the item is not in its row, and neither is the window's `Last Update`, "
         "which says how long ago a price was set and so is another at every call. A row whose "
         "item has a price in force, or lies where nothing can be listed for sale, also has "
         "`price_from`, which says where that comes from, as `show` describes it. `left_out` "
         "says how many rows `limit` kept back. `matched_nothing` holds the names, types and "
         "ids asked for that no place has. `notes` is empty unless `search` is a trade link, "
         "and then has a sentence for each thing the link asks that the search here does not "
         "ask, or reads differently than the trade site does: the items are those that match "
         "the rest. The items are those of the last refresh: this fetches nothing.",
         {PlacesArgument(), SearchArgument(), LimitArgument()},
         ControlKind::Look},
        {ControlToolId::Show,
         "show",
         "One item",
         "Answers one item in full, named by its `id` as a row of `items` says it: that row, "
         "where its price comes from (`price_from`), why it is `legacy`, its `influences`, and "
         "the whole item as `text`.",
         "Answers one item in full, named by its `id` as a row of `items` says it: where it "
         "lies, where its price comes from, and the item as text. The answer is one JSON object "
         "whose `items` has one row: the row `items` "
         "answers for the item, and with it `legacy`, `influences` and `text`. `price_from` is "
         "in every row here, and "
         "says where the price in force comes from: `note` (the item's note, written in the "
         "game), `item` (set on the item in Acquisition), `tab name` (the name of its stash "
         "tab, written in the game), `tab` (set on its tab or character in Acquisition), "
         "`unlistable` (it lies where nothing can be listed for sale, so it has no price), or "
         "`none`. `legacy` is there for an item that can no longer be made in the game, and "
         "lists why. `influences` is there for an item that has an influence or is synthesised "
         "or fractured, and lists them in the game's words: `Shaper Item`, `Fractured Item`. "
         "`text` is the whole item, its lines parted by line breaks: for equipment, "
         "flasks and jewels of Path of Exile 1 as the game copies an item to the clipboard, "
         "which Path of Building reads, and for anything else as Acquisition's window describes "
         "it, which does not mark the lines that are implicit, crafted or fractured. "
         "An id that no item has is refused. An item whose row of `items` has no `id` "
         "cannot be shown. `items` has two rows where Acquisition holds the item in two "
         "places, which it can until the next refresh once the tab the item left was deleted "
         "in the game.",
         {{kIdArgument,
           {{"type", "string"}, {"description", "The item's `id`, as a row of `items` says it."}},
           true}},
         ControlKind::Look},
        {ControlToolId::Searches,
         "searches",
         "Search tabs of the window",
         "Lists the search tabs of Acquisition's window: the `name` of each, which `search` of "
         "`items` takes as `tab`; its `filters`, and `off` where it switches groups off, as "
         "`search` takes them, so a tab's search can be given back with a value changed; how "
         "many `items` match it now; whether the window shows it (`current`); and its search "
         "as a `trade_link`. No tab is shown or changed.",
         "Lists the search tabs of Acquisition's window, in their order there. The answer is "
         "one JSON object whose `searches` has a row for each tab: its `name`, which is what "
         "`search` of `items` takes as `tab`; how many `items` match its filters now, which "
         "is what `items` counts for that tab; and whether it is the one the window shows "
         "(`current`). `filters` is what the tab asks, in the form Acquisition stores a "
         "search in: under the id of each filter that asks something, the filter's state, "
         "and {} for a tab that asks nothing. `off`, where the row has it, lists the groups "
         "of filters that are switched off in the tab. Both are what `search` of `items` "
         "takes under the same keys: {\"search\": {\"filters\": <filters>, \"off\": <off>}} "
         "matches what the tab matches, and with a value changed it is a search of the "
         "caller's own. So a search built in the window is an example of how one is "
         "written. Stat filters that name no modifier are left out: the search form holds "
         "a row or a group that was added and not filled, and they ask nothing. A tab can "
         "ask what `search` refuses of a caller, which is text typed into the Type list "
         "that is none of its choices, or a modifier's name that no item and no game data "
         "has now: `filters` has it as the tab holds it, `tab` runs it, and given back as "
         "`filters` it is refused in the sentence that names what there is. `trade_link` "
         "is the tab's search as a link of the Path of Exile 1 "
         "trade site, as the window's Export Trade Link copies it, for the league chosen "
         "beside that button: `search` of `items` takes it as `trade`. `trade_link_notes`, "
         "where the row has it, lists what of the search the link leaves out or the site "
         "reads differently. A session of Path of Exile 2 has no `trade_link`, and neither "
         "has any session until the game data has loaded. No tab is shown or changed: "
         "`open_search` is the tool that gives a tab filters.",
         {},
         ControlKind::Look},
        {ControlToolId::OpenSearch,
         "open_search",
         "Open a search tab, or change its filters",
         "Gives the search tab `name` of Acquisition's window the filters `search` asks, and "
         "shows it. Where no tab has the name, a new one is made. A tab that has it keeps its "
         "place and view, and the filters it had are gone for good: `searches` says them "
         "beforehand. Refused, with no tab changed, where two tabs have the name, the search "
         "is not read whole, or the user has a dialog or a menu open. Answers whether the tab "
         "was made (`tab`), its row as `searches` answers it, with the `items` that match, and "
         "a trade link's `notes`.",
         "Gives a search tab of Acquisition's window the filters that `search` asks, and shows "
         "that tab, filtered: the user sees it happen, and the search form shows the tab's "
         "filters. `name` says which tab, by its name as `searches` lists it, exactly, "
         "capitals included. Where no tab has the name, a new tab of that name is made after "
         "the others, as a click on `+` makes one. Where one tab has the name, its filters "
         "are replaced by those asked: the tab keeps its name, its place among the tabs and "
         "its view (By Tab or By Item). The filters it had are gone, and the window asks "
         "nothing first: nothing brings them back but giving them again, so read them with "
         "`searches` beforehand where they may matter, and give a name that no tab has "
         "unless the tab is meant to change. Where two or more tabs have the name the call "
         "is refused and no tab is changed, since nothing says which is meant: the user can "
         "rename one in the window, by a right-click on the tab, or another name can be "
         "given, which makes a new tab. `search` is required, and is what `search` of "
         "`items` takes: `filters` with `off`, a trade link as `trade`, or `tab`, which "
         "copies the filters another tab has now. {} asks nothing: every item then matches, "
         "and a tab that has the name is emptied. A search that is not read whole is "
         "refused in the sentence `items` refuses it with, and no tab is made or changed. "
         "The answer is one JSON object. `tab` is `made` for a new tab and `filters "
         "replaced` for one that was there. `searches` has one row, which is the row the "
         "tool `searches` answers for the tab: its `name`, its `filters` and `off` as they "
         "now are, how many `items` match them, `current`, which is true, and its "
         "`trade_link`. `notes` is empty unless `search` is a trade link, and then has a "
         "sentence for each thing the link asks that the tab does not ask, or reads "
         "differently than the trade site does. The tab is stored with the window's other "
         "search tabs, as one the user made: it is there after a restart. What the user "
         "typed into the search form a moment before, which Acquisition takes after a short "
         "pause, is not lost where it belongs to another tab: it is applied to the tab it "
         "was typed into before the other is shown. Typed into the tab whose filters are "
         "replaced, it is replaced with them. While the user has a dialog or a menu of "
         "Acquisition open, the call is refused in a sentence that names it, and no tab is "
         "made or changed: it is the user's to answer or close, and the call can be made "
         "again afterwards. The tool takes no `places`: a search tab is of every stash tab "
         "and character.",
         {NameArgument("The tab's name as `searches` lists it, exactly. A name no tab has "
                       "makes a new tab."),
          SearchToOpen()},
         ControlKind::ActOnSearchTabs},
        {ControlToolId::CloseSearch,
         "close_search",
         "Close a search tab for good",
         "Closes the search tab `name` of Acquisition's window, as Delete Tab of the tab's "
         "menu does. The tab and its filters are gone for good, and the window asks nothing "
         "first: `searches` says the filters beforehand. Refused where no tab has the name "
         "or two have, and while the user has a dialog or a menu open. Answers the names of "
         "the tabs left (`tabs`) and of the one shown (`shown`): where the last tab is closed, "
         "the window makes an empty one.",
         "Closes a search tab of Acquisition's window: the tab that `name` names, exactly, "
         "capitals included, as `searches` lists it. It does what Delete Tab in the menu of "
         "the tab does, and a middle click on the tab, and the user sees the tab go. The tab "
         "is gone for good, with its filters, its name and its view, and the window asks "
         "nothing first. Acquisition keeps a closed search nowhere: nothing brings it back "
         "but `open_search` with the same filters, which `searches` answers beforehand. So "
         "close a tab that the user asked to have closed, or one that `open_search` made for "
         "the task in hand. A name that no tab has is refused, and the sentence names the "
         "tabs there are. A name that two or more tabs have is refused too, and none is "
         "closed, since nothing says which is meant: the user can rename or close one in the "
         "window, by a right-click on the tab. The answer is one JSON object. `closed` is the "
         "name. `tabs` lists the names of the search tabs the window has now, in their order "
         "there, and `shown` is the one of them it shows: where the tab closed was the one "
         "shown, the window shows the tab before it. The window always has a search tab. "
         "Where the last one is closed, it makes a new one that asks nothing and matches "
         "every item, under the name a click on `+` gives (`Search 2`, or the next number "
         "that is free), and `tabs` and `shown` name that one. What is closed is not stored: "
         "it is not there after a restart. While the user has a dialog or a menu of "
         "Acquisition open, the call is refused in a sentence that names it, and no tab is "
         "closed: it is the user's to answer or close, and the call can be made again "
         "afterwards. The tool takes no `places`.",
         {NameArgument("The tab's name as `searches` lists it, exactly.")},
         ControlKind::ActOnSearchTabs},
        {ControlToolId::Help,
         "help",
         "A tool or an argument in full",
         "Says a tool or an argument in full: every key of a tool's answer and every case, or "
         "all that an argument takes. `topic` is the name of a tool or of an argument "
         "(`places`, `search`), or `filters` for every filter a search can ask and how each "
         "is written. Without it the topics are listed. It needs no Acquisition running, but "
         "for `filters`.",
         "Says in full what the list of the tools says shortly. With `topic` the name of a "
         "tool, the answer is what the tool does, every key of what it answers, the cases in "
         "which it refuses or answers differently, and each of its arguments in full. With "
         "`topic` the name of an argument, it is that argument in full. With the topic "
         "`filters` it is what `filters` of `search` takes: how a filter of each kind is "
         "written, and every filter of Acquisition's search form with its id, its name, its "
         "kind and, for a list, its choices. Without `topic` it "
         "lists the topics. The answer is a text, not JSON. `acquisition control` and "
         "`acquisition mcp` answer it themselves, so it is answered where nothing else is: "
         "while Acquisition is not running, nobody is logged in, or Settings > Allow local "
         "control is switched off. The topic `filters` alone is the running Acquisition's to "
         "say, since the item types a search can ask for are those of the game data it has "
         "loaded: it is answered as any other tool is.",
         {{kTopicArgument,
           {{"type", "string"},
            {"description",
             "The name of a tool or of an argument, or `filters`. Without it the topics are "
             "listed."}}}},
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
        QJsonArray required;
        for (const ControlArgument &argument : tool.arguments) {
            properties.insert(argument.name, argument.schema);
            if (argument.required) {
                required.append(argument.name);
            }
        }
        if (!properties.isEmpty()) {
            schema.insert("properties", properties);
        }
        if (!required.isEmpty()) {
            schema.insert("required", required);
        }
        listed.push_back(
            {tool.name, tool.title, tool.summary, schema, tool.kind == ControlKind::Look});
    }
    return listed;
}

namespace {

    // An argument in full, as `help` and a tool's help print it.
    QString ArgumentHelp(const ControlArgument &argument, bool required)
    {
        return QString("%1 (%2%3): %4")
            .arg(argument.name,
                 argument.schema.value("type").toString(),
                 required ? ", required" : "",
                 argument.detail.isEmpty() ? argument.schema.value("description").toString()
                                           : argument.detail);
    }

    // The topics: the tools, then their arguments, each name once, then the
    // filters of a search.
    QStringList HelpTopics()
    {
        QStringList topics;
        for (const ControlTool &tool : ControlTools()) {
            topics << tool.name;
        }
        for (const ControlTool &tool : ControlTools()) {
            for (const ControlArgument &argument : tool.arguments) {
                if (!topics.contains(argument.name)) {
                    topics << argument.name;
                }
            }
        }
        topics << kFiltersTopic;
        return topics;
    }

} // namespace

std::optional<mcp::Called> ControlHelpAnswer(const QJsonObject &arguments)
{
    // Refused as mcp::Protocol refuses an argument a tool does not have, in
    // its words: `acquisition control` answers this tool without one.
    for (const QString &given : arguments.keys()) {
        if (given != kTopicArgument) {
            return mcp::Text(QString("help has no argument `%1`: it takes `%2`")
                                 .arg(given, kTopicArgument),
                             true);
        }
    }
    const QString topics = QString("the topics are `%1`").arg(HelpTopics().join("`, `"));
    const QJsonValue given = arguments.value(kTopicArgument);
    if (!IsGiven(given)) {
        return mcp::Text(QString("`help` says a tool or an argument in full, named by `%1`: %2.")
                             .arg(kTopicArgument, topics));
    }
    if (!given.isString()) {
        return mcp::Text(QString("`%1` is not a text: %2").arg(kTopicArgument, topics), true);
    }
    const QString topic = given.toString();
    if (topic == kFiltersTopic) {
        return std::nullopt;
    }
    if (const ControlTool *tool = FindControlTool(topic)) {
        QStringList lines{QString("%1 (%2): %3")
                              .arg(tool->name,
                                   (tool->kind == ControlKind::Look) ? "looks" : "acts",
                                   tool->description)};
        for (const ControlArgument &argument : tool->arguments) {
            lines << "  " + ArgumentHelp(argument, argument.required);
        }
        return mcp::Text(lines.join('\n'));
    }
    // An argument means the same in every tool that takes it. Whether a
    // call must give it is the tool's, and the tool's help says so.
    for (const ControlTool &tool : ControlTools()) {
        for (const ControlArgument &argument : tool.arguments) {
            if (topic == argument.name) {
                return mcp::Text(ArgumentHelp(argument, false));
            }
        }
    }
    return mcp::Text(QString("there is no topic `%1`: %2").arg(topic, topics), true);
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
            "says so. A tool that looks changes nothing in the window: `status`, to begin with, "
            "says who is logged in and whether a refresh runs; `tabs` lists the stash tabs and "
            "characters; `items` lists the items, or those that match a search; `show` says one "
            "item in full; `searches` lists the window's search tabs with their filters. A tool "
            "that acts does what the window itself does, and the user sees it happen: `refresh` "
            "fetches stash tabs and characters from the game again, or with `lists_only` the "
            "lists of them alone, and can post the user's forum shop; `check` ticks or clears "
            "their refresh check boxes; `menu` triggers an entry of the Tabs menu; `open_search` "
            "makes a search tab, or replaces the filters of one for good; `close_search` closes "
            "a search tab for good. The tools are "
            "described shortly: `help` says one of them, or an argument, in full, and with the "
            "topic `filters` every filter a search can ask."};
}
