// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controltools.h"

#include <QJsonArray>

#include <array>

#include "control/placeselector.h"
#include "version_defines.h"

namespace {

    // The argument of a tool that answers rows, which says how many at most.
    // A tool that acts says in the list of the tools that it acts on every
    // place all the same; of a tool that looks there is nothing to say.
    ControlArgument LimitArgument(ControlKind kind = ControlKind::Look)
    {
        return {kLimitArgument,
                {{"type", "integer"},
                 {"minimum", 0},
                 {"description",
                  QString("The most rows answered: 100 without it, 0 for the counts alone.%1")
                      .arg((kind == ControlKind::Look) ? ""
                                                       : " It never limits what a tool acts on.")}},
                false,
                "The most rows answered: 100 without it, and 10 where `items` answers its "
                "rows in full (`detail`). `matched` counts every row there is "
                "to answer all the same, so 0 answers the count alone. It limits the answer "
                "only: a tool that acts does so on every place selected, whatever the limit. "
                "The tool `places` with the same argument `places` says what a selection means "
                "and changes nothing."};
    }

    // The argument of a tool that answers rows, which says how much of
    // each. `adds` is what `full` adds to a row of the tool, and `listed`
    // and `detail` say the rest of it for the tool, shortly and in full.
    ControlArgument DetailArgument(const char *adds, const QString &listed, const QString &detail)
    {
        return {kDetailArgument,
                {{"type", "string"},
                 {"enum", QJsonArray{kFullDetail}},
                 {"description", QString("`%1` adds to %2. %3").arg(kFullDetail, adds, listed)}},
                false,
                QString("How much each row says. Without it a row is what is needed to go on, "
                        "and short. `%1`, the one value there is, adds to %2. %3 Any other "
                        "value is refused.")
                    .arg(kFullDetail, adds, detail)};
    }

    // The argument of a tool that answers rows, which says how many of them
    // are passed over.
    ControlArgument OffsetArgument()
    {
        return {kOffsetArgument,
                {{"type", "integer"},
                 {"minimum", 0},
                 {"description",
                  "How many rows to pass over: for the rows after an answer's, its `offset` "
                  "plus the rows it had, while `left_out` is not 0."}},
                false,
                "How many of the rows there are to answer are passed over before the first one "
                "answered: 0 without it. The rows are in the same order at every call, so an "
                "answer is gone on from: where its `left_out` is not 0, the same call with "
                "`offset` as this call's `offset` plus the number of rows answered gives the "
                "rows after them. `matched` counts every row all the same, and `left_out` the "
                "rows after those answered, not those passed over. An `offset` of `matched` or "
                "more answers no row. Between two calls a refresh can change what there is: "
                "`matched` then differs."};
    }

    // The argument of a tool that can hold its answer until Acquisition is
    // idle.
    ControlArgument WaitArgument()
    {
        return {kWaitArgument,
                {{"type", "integer"},
                 {"minimum", 0},
                 {"maximum", kLongestWait},
                 {"description",
                  "Seconds to hold the answer, 25 at most, until no refresh runs and the "
                  "stored items are loaded."}},
                false,
                QString("How long the answer is held at most, in whole seconds from 0 to %1. With "
                        "it the answer comes when Acquisition is idle, which is when the items "
                        "it stored are loaded and no refresh runs, or when the time is up, "
                        "whichever is first. Where Acquisition is idle already the answer comes "
                        "at once, as it does with 0 and without the argument. The answer is the "
                        "tool's own in every case, read when it is given: `refresh_running` and "
                        "`items_loaded` say whether the wait ended idle or the time was up. So a "
                        "refresh is followed by one call that waits, `refresh` or `status` with "
                        "`wait`, made again while `refresh_running` is true, and not by asking "
                        "`status` again and again. Other calls are answered while one waits. "
                        "%1 is the most because `acquisition control` and `acquisition mcp` "
                        "wait 30 seconds for an answer; any other value is refused, and nothing "
                        "is done. A call that waits is not answered where Acquisition is closed "
                        "or Settings > Allow local control is switched off meanwhile: the caller "
                        "is told that Acquisition closed the connection.")
                    .arg(kLongestWait)};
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
            SearchKey{
                kFiltersKey,
                "what each filter of the search form asks, as {\"category\": \"Rings\", "
                "\"corrupted\": true, \"item_level\": {\"min\": 75}, \"mods\": {\"+# to maximum "
                "Life\": {\"min\": 60}}}: a key is that of an item's row where a row says "
                "the same, and one no filter has is refused with the list",
                "what each filter of Acquisition's search form asks: a JSON object with a "
                "key for each filter that asks something, and under it the plainest value "
                "the filter's kind has, as in {\"category\": \"Rings\", \"corrupted\": true, "
                "\"price\": false, \"item_level\": {\"min\": 75}, \"mods\": {\"+#% total to "
                "Cold Resistance\": {\"min\": 30}}}. A flag takes true or false, a list its "
                "choice, a text the text, a range `min` and `max` or one of them, and the "
                "modifiers a range under the name of each, or true for an item that has "
                "it. A filter's key is a word. Where an item's row says what the filter "
                "asks, it is the row's key (`category`, `corrupted`, `item_level`, "
                "`price`); otherwise it is the filter's name in words (`required_level`, "
                "`sockets`, `map_tier`). An item matches when it matches every "
                "filter. It says what a trade link cannot (whether an item has a price, "
                "the place it is in, whether it is legacy), names a modifier by the game's "
                "text, and is read in a session of Path of Exile 2 as in one of Path of "
                "Exile 1. Beside it, and only with it, `off` lists the groups of filters "
                "that are switched off and so ask nothing, as the check box of a group "
                "in the search form does: {\"filters\": {...}, \"off\": [\"weapon\"]}. "
                "A search that is not read whole is refused, and the sentence names what "
                "there is: for a key that no filter has, the keys; for a value that is "
                "not of the filter's kind, what the kind takes; for a choice a list "
                "does not have, its choices; for a modifier that no item and no game "
                "data has, the nearest names. It is refused until the game data has "
                "loaded. `help` with the topic `filters` lists every filter with its key, "
                "its kind and its choices, and says what the stats ask beyond a range for "
                "each modifier (an item without one, a count, a weighted sum). Acquisition "
                "stores a search in another form, each filter under its id with its "
                "state, as {\"misc_filters.corrupted\": {\"choice\": true}}: `searches` "
                "answers the filters of each search tab in that form, and it is read here "
                "too, so what `searches` answers can be given back",
                {{"type", "object"}}},
            SearchKey{kTradeKey,
                      "a search link of the Path of Exile 1 trade site, or its id",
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
                      "the name of a search tab of the window",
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
        QString detail
            = "What the items must match, as one JSON object with one of these keys. It asks "
              "what Acquisition's search form asks, and is what a search tab of the window "
              "holds.";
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
                          "With `filters` goes `off`, the groups of filters switched off.")
                      .arg(keys.join("; or "))},
                 {"properties", properties},
                 {"additionalProperties", false}},
                false,
                detail};
    }

    // The argument of `items` that selects items by what their rows say
    // (kItemsArgument). The keys are those of a row, which a row shows and
    // a refusal lists: they are not listed here, where the columns of the
    // window's item list are not known.
    ControlArgument ItemsArgument()
    {
        return {
            kItemsArgument,
            {{"type", "object"},
             {"description",
              "Which items are meant, by what their rows say: one JSON object with "
              "keys of a row: a text by one text or a list, a number by {\"min\": 1, "
              "\"max\": 9}, any key by true or false, whether the row says it. Also "
              "`legacy` and `influences`, which a row has with `detail`. A key no "
              "row has is refused with the list of them."}},
            false,
            "Which items are meant, by what their rows say, as one JSON object: a key of it "
            "is a key of an item's row, and an item is meant when its row has what the key "
            "asks. It is read as `places` is, by the same rule. A text is asked by one text "
            "or by a list of alternatives, each exact, capitals included: {\"category\": "
            "[\"Rings\", \"Amulets\"]}. A number is asked by its bounds, {\"item_level\": "
            "{\"min\": 75}}, with `min`, `max` or both. Any key is also asked by true or "
            "false, which ask whether the row says the key: {\"corrupted\": true} means "
            "the corrupted items, {\"price\": false} those without a price, and "
            "{\"legacy\": true} those that can no longer be made. A flag is asked in no "
            "other way. The keys are those a row can have: `id`, `place`, `place_id`, "
            "`container`, `rarity`, `category` and `price_from`; the key of each column of the "
            "window's "
            "item list, which the topic `items` names with the tool, a text, a number or a "
            "flag as it is in a row; and `legacy` and `influences`, which only a row in full has "
            "(`detail`) and which are read for the selecting whether the answer is in full "
            "or not. Under those two a row has a list of texts, and one of them equal is "
            "enough. `text` and `mods` are no keys: what an item has of a modifier is asked "
            "through `search`. A number's key under which a row has a text is within no "
            "bounds. The keys narrow each other, and "
            "`items` narrows with `places` and `search`: the items are those meant that are "
            "in the places selected and match the search. {} means every item, and so does "
            "a call without the argument. A list that is empty means none. A key that no "
            "row has, or a value that is not of the key's kind, is refused, and the "
            "sentence lists the keys with what each takes. A text asked that no item has "
            "is no error: the answer lists it under `matched_nothing`, as in {\"items\": "
            "{\"category\": [\"Quivers\"]}}. It is a text that no item Acquisition holds "
            "has, wherever the item lies and whatever the search asks: an item that "
            "`places` or `search` leaves out is held all the same. `id` is a text key as "
            "any other: {\"id\": \"...\"} means one item, by its `id` as a row says it, "
            "and a list of ids several items in one call, whose rows are in the order of "
            "the places and not in that of the list. An item can lie in two places, which "
            "Acquisition can hold until the next refresh once the tab the item left was "
            "deleted in the game: its id then has two rows, each with the price in force "
            "where that copy lies. An item whose row has no `id` answers to nothing asked "
            "of `id` but false."};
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
            = QString("What the tab is to ask, as `%1` of `items` takes it: `%2`, as "
                      "{\"category\": \"Rings\", \"corrupted\": true} (with `%3`), `%4`, or `%5`, "
                      "which copies another tab's. {} asks nothing.")
                  .arg(kSearchArgument, kFiltersKey, kOffKey, kTradeKey, kTabKey);
        search.schema.insert("description", listed);
        return search;
    }

} // namespace

QString ArgumentType(const ControlArgument &argument)
{
    const QJsonValue type = argument.schema.value("type");
    if (!type.isArray()) {
        return type.toString();
    }
    QStringList types;
    for (const QJsonValue one : type.toArray()) {
        types << one.toString();
    }
    return types.join(" or ");
}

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
         "the stored items are loaded (`items_loaded`), whether a refresh runs, how and when "
         "the last one ended, and whether a clean refresh posts the user's forum shop "
         "(`automatic_shop_update`). Call it first. With `wait` it answers once no refresh "
         "runs, which follows a refresh in one call.",
         "Says who is logged in to the running Acquisition (account, realm, league), what its "
         "status bar says, whether a refresh of the stash tabs and characters is running, and how "
         "the last one of this run ended: `clean`, `completed, <n> skipped`, `failed`, or `none` "
         "when there was none. `last_refresh_ended` says when it ended, a time in UTC written "
         "as `fetched` of a place is, `2026-12-30T10:11:12Z`, and is left out when there was "
         "none: `last_refresh` reads the same after two refreshes that ended alike, and the "
         "time tells the one just asked for from one before it. `items_loaded` is false while "
         "Acquisition, after its start, still "
         "reads the stash tabs, characters and items it stored: until it is true `places` and "
         "`items` list nothing and `refresh` is refused, so wait for it and ask again. "
         "`automatic_shop_update` says whether the user has the automatic "
         "shop update switched on: while it is true, every refresh that ends clean posts the "
         "user's forum shop if it has changed, also a refresh that a tool starts. A session "
         "without a forum shop (Path of Exile 2) has no such key. The answer is one JSON "
         "object. Call it first. With `wait` the answer is held until Acquisition is idle, "
         "which is when `items_loaded` is true and `refresh_running` is false, or until the "
         "time is up, and is read then: so one call follows a refresh to its end, or the "
         "start of Acquisition until the items are loaded, and it is made again while "
         "`refresh_running` is true or `items_loaded` is false.",
         {WaitArgument()},
         ControlKind::Look},
        {ControlToolId::Places,
         "places",
         "Stash tabs and characters",
         "Lists the stash tabs and characters of the league that Acquisition knows, or those "
         "its argument `places` selects, a row for each: what each key of that argument says "
         "of it, left out where it says nothing (a character has no `type`). Any key also takes "
         "true or false, whether a row says it: {\"fetched\": false} is the places never "
         "fetched. It fetches nothing.",
         "Lists the stash tabs and characters of the league that Acquisition knows, or those "
         "its argument `places` selects. The tool has the name of the argument that selects "
         "places in every tool that takes them, and a row has the argument's keys: what the "
         "tool says of a place is what the argument can ask. The answer is one JSON object. "
         "`matched` counts the places selected. Its `places` has a row for each, the tabs by "
         "their position in the stash and then the characters by name. A row says of its "
         "place what the keys of the argument say, each under its key: the keys are listed "
         "with the argument, below. A key that "
         "says nothing of the place is left out: the row of a character has no `type`, and "
         "that of a tab in no folder has no `folder`. So what a row says can be asked: its "
         "`id` means this place alone in the argument `places` of any tool, and true or "
         "false of any key asks whether a row says it. `left_out` says "
         "how many rows there are after those answered, which `limit` kept back: `offset` "
         "asks for them. `matched_nothing` holds the texts asked for that no place has, by "
         "argument and key, as in {\"places\": {\"name\": [\"Sale 9\"]}}, and is {} where "
         "every text matched.",
         {PlacesArgument(), LimitArgument(), OffsetArgument()},
         ControlKind::Look},
        {ControlToolId::Refresh,
         "refresh",
         "Refresh stash tabs and characters",
         "Fetches the stash tabs and characters `places` selects from the game again; {} means "
         "every one, new ones included. With `lists_only` in place of `places` it fetches the "
         "lists of them alone: new ones come to be known, and no items. A call gives one of the "
         "two. It answers at once with `refresh_running` and the rows of the places before "
         "anything is fetched; with `wait`, when the refresh has ended, with how "
         "(`last_refresh`) and the rows as fetched. It is refused "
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
         "the tool `places` lists, and a refresh of those fetches the items of no other: a place "
         "that is "
         "new is not among them until {} or `lists_only` has fetched the lists. With `lists_only` "
         "true it "
         "fetches the list of the stash tabs and the list of the characters and nothing else, as "
         "Tabs > Fetch tabs list in the window does: a stash tab or a character that is new in "
         "the game comes to be known, and the tool `places` lists it afterwards; what its row says "
         "of a place from the lists, such as its name and its folder, is brought up to date; and "
         "no place's items are fetched. The answer is one JSON object. Without `wait` it "
         "comes at once, before anything is fetched; with `wait` it is held until the refresh "
         "has ended or the seconds have passed, whichever is first. `refresh_running` says "
         "whether a refresh runs when the answer is given, as the same key of `status` does. "
         "Where it is true, the refresh was just started, or the time was up first, and `then` "
         "says how to go on: `status` with `wait` answers when the refresh has ended, and is "
         "called again while its `refresh_running` is true. Where the refresh has ended, the "
         "answer has `last_refresh` and `last_refresh_ended`, which say how it ended and when, "
         "as the same keys of `status` do; for one that `failed`, the `status` line of "
         "`status` says why. `matched`, `places`, `left_out` and `matched_nothing` say of "
         "which places, as the tool `places` answers the same `places` when the answer is "
         "given. Without `wait` that is before anything is fetched: a row's `fetched` and "
         "`items` are of the refresh before this one, and a place that is new has no row. In "
         "an answer that waited until the refresh had ended, a row is the place as the refresh "
         "fetched it, and {} has the rows of the places it newly listed; where the time was up "
         "first, a row is as far as the refresh had come. With `lists_only` the answer has "
         "none of the four. Fetching the lists alone is a refresh in all of this. Where the keys "
         "of "
         "`places` select nothing, nothing is started, nothing is waited for and "
         "`refresh_running` is false. Where places are selected and `refresh_running` is false "
         "with no `last_refresh` beside it, none will end: Acquisition started none, as "
         "for a stash tab that the game no longer lists, or the refresh failed at once, and "
         "`status` says which in its `status` and `last_refresh`. While a refresh is running "
         "none is started and the call is refused at once, whatever `wait` says, and so it is "
         "while Acquisition still loads what it stored, until `items_loaded` of `status` is "
         "true: no refresh is kept for later, and `status` with `wait` answers when either is "
         "over. A refresh started here ends as one started in the window does, "
         "the automatic shop update included: where `status` says `automatic_shop_update` is "
         "true, a refresh that ends clean posts the user's forum shop if it has changed.",
         {PlacesArgument(),
          {kListsOnlyArgument,
           {{"type", "boolean"},
            {"description",
             "True fetches the lists of the stash tabs and of the characters alone. `places` "
             "is refused with it."}},
           false,
           "True fetches the list of the stash tabs and the list of the characters from the "
           "game and nothing else, as Tabs > Fetch tabs list in Acquisition's window does. It "
           "is how a stash tab or a character that is new in the game comes to be known, and "
           "how what the lists say of a place, such as its name and its folder, is brought up "
           "to date without its items being fetched. `places` says whose items to fetch, and "
           "here none are: a call that gives both is refused, also with {} for `places`. False "
           "is as a call without the argument."},
          WaitArgument(),
          LimitArgument(ControlKind::Act)},
         ControlKind::Act},
        {ControlToolId::Check,
         "check",
         "Check or uncheck stash tabs and characters",
         "Checks or unchecks the refresh checkbox of the stash tabs and characters `places` "
         "selects, and answers their rows as the tool `places` does. A refresh of the checked "
         "tabs fetches the places that are checked. It fetches nothing itself.",
         "Checks or unchecks the refresh checkbox of the stash tabs and characters `places` "
         "selects, as Check Selected and Uncheck Selected in Acquisition's window do for the "
         "rows selected there. A refresh of the checked tabs, which is `refresh` with "
         "{\"checked\": true} for `places`, Tabs > Refresh checked tabs in the window and the "
         "window's automatic refresh, fetches the places that are checked and no other. "
         "`places` and `checked` are both required: {} for `places` means every stash tab and "
         "character. The answer is what the tool `places` answers "
         "for the same places once they are written. A place that is `locked` is always "
         "refreshed, because it or an item in it has a price: it stays `checked` whatever is "
         "asked, and its row says so. Nothing is fetched.",
         {PlacesToActOn(),
          {kCheckedArgument,
           {{"type", "boolean"},
            {"description",
             "True checks the places selected, false unchecks them. The key `checked` of "
             "`places` is another thing: which places are meant."}},
           true},
          LimitArgument(ControlKind::Act)},
         ControlKind::Act},
        {ControlToolId::Items,
         "items",
         "Items of stash tabs and characters",
         "Lists the items held in the league. `items` selects them "
         "by what their rows say, exactly, read as `places` is: {\"item_level\": "
         "{\"min\": 75}, \"corrupted\": true, \"price\": false}. `search` asks what "
         "the search form asks (part of a name; no quality as quality 0; "
         "modifiers, sockets), which a search tab can hold. `places` narrows to "
         "the places it means. They narrow each other, and `matched` counts the "
         "items. A row has `id`, `place`, `place_id`, `container`, `rarity`, "
         "`category`, `price_from`, a key in words for each column of the window's item "
         "list (`name`, `price`, ...), a number as a number and a flag as true, "
         "and under `mods` what the item has of each modifier `search` asks "
         "for; a key that says nothing is left out. A price is a text such as "
         "`b/o 5 chaos`, and nothing converts or orders prices. It fetches "
         "nothing.",
         "Lists the items Acquisition holds in the league: all of them, or those whose rows "
         "say what `items` asks, or those in the stash tabs and characters `places` selects, "
         "or those that match what `search` asks; the three narrow each other. `items` asks "
         "what a row says, exactly, under the row's own keys: "
         "{\"items\": {\"item_level\": {\"min\": 75}, \"corrupted\": true, \"price\": "
         "false}} means the corrupted items of level 75 or more that have no price. `search` "
         "asks what the filters of the window's search form ask, or a trade link, or what a "
         "search tab asks, and is what a search tab can hold: {\"search\": {\"filters\": "
         "{\"category\": \"Rings\", \"mods\": {\"+#% total to Cold Resistance\": {\"min\": 30}}}}} "
         "means the rings with 30 or more cold resistance in all. Where a row says what a "
         "filter asks, the two take the same key, and they differ in this: a row's text is "
         "asked whole, capitals included, where a filter finds a part of it in any case, so "
         "part of a name finds an item through `search` alone; and an item without quality "
         "has no `quality` in its row, where the filter counts it as quality 0. What only a "
         "filter asks (modifiers, sockets, requirements) goes through `search`; what only a "
         "row says (`id`, `place_id`, `container`, `price_from`), a list of alternatives, and "
         "whether a row "
         "says a key, through `items`. The answer "
         "is one JSON object. "
         "`matched` counts the items. `items` has a row for each, place after place in the "
         "order the tool `places` lists "
         "them. A row has the item's `id`, which is a key of `items` as every key of a row "
         "is: {\"items\": {\"id\": \"...\"}} means that item. The game gives some items "
         "none (a skill that an item grants, in Path of Exile 2), and such a row has no `id`: "
         "it answers to nothing asked of `id` but false. A row also has the `place` the item "
         "is in, by its name, and `place_id`, which means that place alone in `places`; "
         "`container` for an item on a character that is neither worn nor carried: "
         "`guardian` (on its guardian), `wickerman` (attached to its Wickerman) or `skills` "
         "(among its skill gems, in Path of Exile 2); its "
         "`rarity` (`Normal`, `Magic`, `Rare`, `Unique` or `Unique (Foil)`; none for an item "
         "that has no rarity, such as a gem) and its `category` (its item class, as `Rings` or "
         "`Body Armours`; none for an item whose base type the game data does not have), each "
         "as the list of the filter `rarity` or `category` spells the choice, so that "
         "what a row says can be asked of a search too; and "
         "what each column of the item list in Acquisition's window says of the item, under "
         "a key in words where the window's heading is short: `name`, `price` (the price in "
         "force, as a text: `b/o 5 chaos` asks that much and takes offers, `price 5 chaos` is "
         "a fixed price, `no price` lists the item without one, and `[ignore]` keeps it out of "
         "the shop; the amounts are in the currency named and no tool converts or orders "
         "them), `quality`, `stack_size`, `corrupted`, `crafted` (it has a crafted modifier: "
         "the window's `Mast`), `enchanted`, `physical_damage`, `elemental_damage` (up to "
         "three, parted by a comma), `chaos_damage`, `attacks_per_second`, `dps`, "
         "`physical_dps`, `elemental_dps`, `chaos_dps`, `crit_chance`, `armour`, `evasion`, "
         "`energy_shield`, `block_chance`, `gem_level` and `item_level`. `corrupted`, `crafted` "
         "and `enchanted` are flags: true, or not in the row. `quality`, `stack_size`, "
         "`attacks_per_second`, the four of damage per second, `crit_chance`, `armour`, "
         "`evasion`, `energy_shield`, `block_chance`, `gem_level` and `item_level` are numbers, "
         "as in {\"quality\": 20}: a chance is the number of its per cent, 5 where the window "
         "shows `5.00%`, and `stack_size` is how many the stack holds, 5 where the window "
         "shows `5/40`: the size it can have is in the item's `text`. One whose text is no "
         "number stays that text. The others are texts, as the window shows them: a damage is "
         "`5-9`. "
         "A key that says nothing of the item is not in its row. The window's `Inf` shows "
         "symbols and no text, and its key is `influences`, which a row in full says in "
         "words and `items` can ask at any time. And no row has the "
         "window's `Last Update`, "
         "which says how long ago a price was set and so is another at every call. A row whose "
         "item has a price in force, or lies where nothing can be listed for sale, also has "
         "`price_from`, which says where that comes from: `note` (the item's note, written in "
         "the game), `item` (set on the item in Acquisition), `tab name` (the name of its stash "
         "tab, written in the game), `tab` (set on its tab or character in Acquisition) or "
         "`unlistable` (it lies where nothing can be listed for sale, so it has no price). "
         "Where the search asks for modifiers by name (`mods` of `filters`, the "
         "stats of a trade link, the stat filters of a tab), a row has `mods`: under the name "
         "of each modifier asked for that the item has, the number the item has of it, which "
         "is the number the filter read, as in {\"mods\": {\"+# to maximum Life\": 69}}. A "
         "modifier is there once, whatever its group and whether its row gives a range; one "
         "the item lacks is not there, and an item that has none of them has no `mods`. So "
         "the items a search finds can be put in order by a modifier without their `text`. "
         "`left_out` "
         "says how many rows there are after those answered, which `limit` kept back: "
         "`offset` asks for them. `matched_nothing` holds the texts asked for that nothing has, by "
         "argument and key: under `places` those that no place has, and under `items` those "
         "that no item held has, as in {\"places\": {\"name\": [\"Sale 9\"]}, \"items\": "
         "{\"category\": [\"Quivers\"]}}; it is {} where every text matched. `notes` is "
         "empty unless `search` is a trade link, "
         "and then has a sentence for each thing the link asks that the search here does not "
         "ask, or reads differently than the trade site does: the items are those that match "
         "the rest. The items of a place are those of its last refresh, whose time its row of "
         "the tool `places` says as `fetched`: this fetches nothing.",
         {ItemsArgument(),
          PlacesArgument(),
          SearchArgument(),
          DetailArgument(
              kFullItems,
              QString("Then %1 rows are answered without `limit`, not %2.")
                  .arg(kFullRowsUnlessLimited)
                  .arg(kRowsUnlessLimited),
              QString("`text` is the whole item, its lines parted by line breaks: for "
                      "equipment, flasks and jewels of Path of Exile 1 as the game copies an "
                      "item to the clipboard, which Path of Building reads, and for anything "
                      "else as Acquisition's window describes it, which does not mark the "
                      "lines that are implicit, crafted or fractured. `legacy` is there for an "
                      "item that can no longer be made in the game, and lists why. "
                      "`influences` is there for an item that has an influence or is "
                      "synthesised or fractured, and lists them in the game's words: `Shaper "
                      "Item`, `Fractured Item`. A row in full is several times a plain one, "
                      "so without `limit` an answer in full has at most %1 rows, where a plain "
                      "one has %2; a `limit` given is as given. With an `id` under `items` "
                      "it says one item in full, or with a list of ids several in one call. "
                      "The tool `searches` takes `detail` "
                      "too, and there `full` adds a tab's `trade_link`: the topic `searches` "
                      "says it.")
                  .arg(kFullRowsUnlessLimited)
                  .arg(kRowsUnlessLimited)),
          LimitArgument(),
          OffsetArgument()},
         ControlKind::Look},
        {ControlToolId::Searches,
         "searches",
         "Search tabs of the window",
         "Lists the search tabs of Acquisition's window: the `name` of each, "
         "which `search` of `items` takes as `tab`; its `filters` as stored, "
         "under the filters' ids, and `off` where it switches groups off, which "
         "`search` takes too, so a tab's search can be given back changed; how "
         "many `items` match it now; and whether the window shows it "
         "(`current`). No tab is shown or changed.",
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
         "caller's own. A caller writes a search more shortly, under each filter's key with "
         "a plain value (`search`): `help` with the topic `filters` lists every filter with "
         "its key and its id. Stat filters that name no modifier are left out: the search form "
         "holds "
         "a row or a group that was added and not filled, and they ask nothing. A tab can "
         "ask what `search` refuses of a caller, which is text typed into the Type list "
         "that is none of its choices, or a modifier's name that no item and no game data "
         "has now: `filters` has it as the tab holds it, `tab` runs it, and given back as "
         "`filters` it is refused in the sentence that names what there is. With `detail` "
         "a row also has the tab's search as a link of the trade site. No tab is shown or "
         "changed: `open_search` is the tool that gives a tab filters.",
         {DetailArgument(kFullSearches,
                         "For a link to give the user: `filters` says the same, shorter.",
                         "`trade_link` is the tab's search as a link of the Path of Exile 1 trade "
                         "site, as the window's Export Trade Link copies it, for the league "
                         "chosen beside that button: `search` of `items` takes it as `trade`. "
                         "`trade_link_notes`, where the row has it, lists what of the search "
                         "the link leaves out or the site reads differently. A session of Path "
                         "of Exile 2 has no `trade_link`, and neither has any session until "
                         "the game data has loaded. A link is long, and says again what "
                         "`filters` says: it is for the user to open on the trade site, and a "
                         "search is given back to `items` or `open_search` by its `filters`.")},
         ControlKind::Look},
        {ControlToolId::OpenSearch,
         "open_search",
         "Open a search tab, or change its filters",
         "Gives the search tab `name` of Acquisition's window the filters `search` asks, and "
         "shows it. Where no tab has the name, a new one is made. A tab that has it keeps its "
         "place and view, and the filters it had are gone for good: `searches` says them "
         "beforehand. Refused, with no tab changed, where two tabs have the name or the user "
         "has a dialog or a menu open. Answers whether the tab was made (`tab`) and its row as "
         "`searches` answers it.",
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
         "now are, in the form they are stored in whichever way they were asked, how many "
         "`items` match them, and `current`, which is true. It has no "
         "`trade_link`: `searches` with `detail` says a tab's. `notes` is empty unless `search` is "
         "a trade link, and then has a "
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
         "all that an argument takes. `topic` names one (`search`; `places` and `items` are both), "
         "or is "
         "`filters`: every filter a search can ask, and how each is written. It needs no "
         "Acquisition running, but for `filters`.",
         "Says in full what the list of the tools says shortly. With `topic` the name of a "
         "tool, the answer is what the tool does, every key of what it answers, the cases in "
         "which it refuses or answers differently, and each of its arguments in full. With "
         "`topic` the name of an argument, it is that argument in full. `places` and `items` "
         "are each the name of a tool and of an argument, and the one topic says both: the "
         "tool, and under it the argument in full. With the topic "
         "`filters` it is what `filters` of `search` takes: how a filter of each kind is "
         "written, and every filter of Acquisition's search form with its key, its id, its "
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
                 ArgumentType(argument),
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
    // call must give it is the tool's, and the tool's help says so. A name
    // that is also a tool's was answered above, with the tool: `places` and
    // `items`, whose own argument of that name is said in full under it.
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
            "says who is logged in and whether a refresh runs, and with `wait` answers when none "
            "does; `places` lists the stash tabs and "
            "characters, and is the argument that selects them in any tool by what its rows say; "
            "`items` lists the items, or those its argument `items` selects by what their "
            "rows say, as {\"item_level\": {\"min\": 75}, \"price\": false} or an `id`, "
            "its `search` asks what the search form's filters ask, in the same words where a "
            "row says it, as {\"filters\": {\"category\": \"Rings\", \"mods\": {\"+# to maximum "
            "Life\": {\"min\": 60}}}}, and with `detail` each row is in full; `searches` lists the "
            "window's search "
            "tabs with their "
            "filters. A tool "
            "that acts does what the window itself does, and the user sees it happen: `refresh` "
            "fetches stash tabs and characters from the game again, or with `lists_only` the "
            "lists of them alone, can post the user's forum shop, and with `wait` answers when "
            "it has ended; `check` ticks or clears "
            "their refresh check boxes; `open_search` makes a search tab, or replaces the "
            "filters of one for good; `close_search` closes a search tab for good. The tools are "
            "described shortly: `help` says one of them, or an argument, in full, and with the "
            "topic `filters` every filter a search can ask."};
}
