# Local control: a command line and an MCP server

Acquisition can let another program on your computer look at it and drive it
while it runs: a command you type or script, or an AI agent's client. The
program asks the Acquisition window you have open; it does not log in, fetch
or store anything itself. It works only while

- Acquisition is running,
- you are logged in, so the main window is open, and
- **Settings > Allow local control** is ticked.

In any other case the program says in one sentence that nothing answers.

## Allowing it

**Settings > Allow local control** is off until you tick it, and stays as you
left it for the next start. While it is on, the right of the status bar says
**Local control on**, and names the tool that was called last.

Only programs that run as you, on this computer, can reach it. Acquisition
opens no network port for it. While it is on, Acquisition keeps a folder
`control` in the [data directory](getting-started.md#where-your-data-lives)
with one file, `socket`, in it (on Windows a named pipe, and neither), which
is how the other program finds the window that uses that directory.
Acquisition makes the folder itself and lets only your own user into it,
because on some systems, macOS among them, a socket file's own permissions
keep nobody out.

If it cannot be switched on, the entry stays unticked and the status bar
says why. The same holds at a login where it was left on and cannot start:
it is then off until you tick the entry again. A data directory whose path is very long, about a hundred
characters, cannot be listened on: the system limits how long a socket's
path may be.

What a tool answers is read by whoever called it. If that is an AI agent, the
answer, which holds your account name, or your items and their prices, goes
to the agent's model and so to its provider. No tool answers with your login token, your POESESSID or a line
of the log.

Tools are of two kinds. One that *looks* changes nothing in the window: not
your search, your selection or the tab you are on. One that *acts* does what
an entry of the window's own menus does, and you see it happen.

## The command line

The command is Acquisition's own program, with `control` as its first word:

```
acquisition control status
```

```
{
    "account": "YourAccount#1234",
    "automatic_shop_update": false,
    "items_loaded": true,
    "last_refresh": "clean",
    "league": "Standard",
    "realm": "pc",
    "refresh_running": false,
    "status": "Ready: Received 12 stash tabs"
}
```

`acquisition control` alone lists the tools, with what each does and takes
in a few sentences. A tool's arguments, where it takes any, follow it as one
JSON object. If Acquisition was started with `--data-dir`, give the command
the same option.

The tool `help` says one tool or one argument in full, and is answered also
while Acquisition is not running:

```
acquisition control help '{"topic": "items"}'
acquisition control help '{"topic": "places"}'
```

Right after a start Acquisition still reads the stash tabs, characters and
items it stored, which takes some seconds on a large account. The tools
answer from the login on, and until the load has ended `items_loaded` is
`false`, `tabs` and `items` list nothing, and `refresh` starts nothing. A
script that starts with Acquisition waits for `items_loaded` to be `true`.

On Windows the program is `acquisition.exe` in the folder Acquisition was
installed to. It has no console window of its own, so typed at a command
prompt it prints nothing: run it with its output piped or sent to a file, as
an agent or a script does.

| Exit status | Meaning |
|---|---|
| 0 | the tool answered |
| 1 | the tool answered that it could not do what was asked |
| 2 | the command line is not understood, or names no such tool |
| 3 | nothing answers for the data directory |

## For an AI agent: the MCP server

`acquisition mcp` is the same tools as a Model Context Protocol server on its
standard input and output. An agent's client starts it and may do so before
Acquisition is running: the server lists its tools at once, and each call is
passed to the Acquisition that is running then.

Most clients read this form; put it where yours keeps its servers, with the
full path of the program:

```json
{
  "mcpServers": {
    "acquisition": {
      "command": "/path/to/acquisition",
      "args": ["mcp"]
    }
  }
}
```

Add `"--data-dir", "/path/to/dir"` to the arguments if Acquisition runs on
another data directory than its own.

A client sends an agent the list of the tools with everything the agent
reads, whether it uses a tool or not. So the list says each tool and argument
shortly: what it does, what it changes, what it takes. What a tool's answer
holds key by key, and its rarer cases, the agent asks the tool `help` for
when it needs them. What must be known before a tool is used, such as that a
refresh can post your forum shop, is in the short text as well.

## The tools

| Tool | Kind | What it answers |
|---|---|---|
| `status` | looks | who is logged in (account, realm, league), what the status bar says, whether a refresh is running, and how the last refresh of this run ended: `clean`, `completed, <n> skipped`, `failed`, or `none`; whether Acquisition has loaded what it stored (`items_loaded`); and whether **Shop > Automatically update shop** is ticked (`automatic_shop_update`) |
| `tabs` | looks | the stash tabs and characters Acquisition knows in the league, or those its argument `places` selects, a row for each |
| `menu` | acts | triggers one of the few entries of the window's menus that it serves, and says that it did; without an argument, lists those entries |
| `refresh` | acts | refreshes the stash tabs and characters its argument `places` selects, and says whether a refresh then runs; refused while one is running already |
| `check` | acts | ticks or clears the refresh check box of the stash tabs and characters its argument `places` selects, and answers their rows as `tabs` does |
| `items` | looks | the items Acquisition holds in the league, or those in the stash tabs and characters its argument `places` selects, or those that match what its argument `search` asks, a row for each |
| `show` | looks | one item, named by its `id`: its row, where its price comes from, and the whole item as text |
| `searches` | looks | the search tabs of the window: the name of each, how many items match it, which one is shown, and its search as a trade site link |
| `help` | looks | one tool or one argument in full, named by its argument `topic`; without it, the topics. Answered without Acquisition |

### `tabs`

```
acquisition control tabs '{"places": {"names": ["Sale 1"]}}'
```

```
{
    "left_out": 0,
    "matched": 1,
    "matched_nothing": {},
    "places": [
        {"checked":true,"folder":"Shop","id":"a1b2c3d4e5","items":31,"locked":false,"name":"Sale 1","type":"PremiumStash"}
    ]
}
```

The answer is one JSON object, with each row on a line of its own.

- `matched` is how many stash tabs and characters were selected, and `places`
  has a row for each: the tabs by their position in the stash, then the
  characters by name. The order is the same at every call.
- A row has the `name` of the tab or character; its `type`, which for a stash
  tab is the game's own word (`PremiumStash`, `QuadStash`, `MapStash`,
  `CurrencyStash` and so on) and for a character is `Character`; the `folder`
  the tab is in, if it is in one; and how many `items` of it Acquisition
  holds.
- A row's `id` is the one the game gives the tab or the character. Two tabs
  can have one name, and never one id: use it in `places` to mean that tab
  and no other.
- `checked` says whether **Refresh checked tabs** fetches it. `locked` says
  that it is [always refreshed](pricing.md#prices-set-in-the-game), whatever
  its check box says, because it or an item in it has a price; such a tab is
  `checked` too.
- At most 100 rows are answered, or as many as the argument `limit` says:
  `{"limit": 500}`. `left_out` says how many rows that kept back. `matched`
  counts them all the same, so `{"limit": 0}` only counts.
- `matched_nothing` holds the names, types and ids you asked for that no tab
  or character has: `{"names": ["Sale 9"]}`. That is not a failure.

Acquisition knows the tabs and characters of the lists it fetched last
(**Tabs > Fetch tabs list**, or any refresh). The tool does not say when a tab
was last fetched.

### `menu`

```
acquisition control menu
```

```
{
    "actions": [
        {"enabled":true,"name":"actionFetchTabsList","text":"Fetch tabs list"},
        {"enabled":true,"name":"actionRefreshCheckedTabs","text":"Refresh checked tabs"},
        {"enabled":true,"name":"actionRefreshAllTabs","text":"Refresh all tabs"}
    ]
}
```

Without an argument the tool lists the menu entries it serves, and does
nothing else. These three entries of the **Tabs** menu are all of them: no
entry of the **Shop** menu and none of the POESESSID can be triggered through
local control.

- A row has the `name` the tool knows the entry by, its `text` in the menu,
  and whether it is `enabled`. An entry that can be ticked also says whether
  it is `checked`.

The argument `action` takes a `name`, and triggers that entry:

```
acquisition control menu '{"action": "actionRefreshCheckedTabs"}'
```

```
{
    "text": "Refresh checked tabs",
    "then": "status says what follows",
    "triggered": "actionRefreshCheckedTabs"
}
```

- The entry does what it does when you click it, and you see it happen in the
  window.
- The tool answers as soon as it has triggered the entry. It does not wait
  for a refresh to end, and does not say how it went: `status` says whether a
  refresh is running, and how the last one ended.
- While a refresh is running the three entries are not `enabled`, in the
  window as here: Acquisition runs one refresh at a time. The tool refuses an
  entry that is not enabled, and says so. `status` says whether a refresh is
  running.
- A refresh started here ends as one you start in the window does, the
  [automatic shop update](forum-shop.md) included: while **Shop >
  Automatically update shop** is ticked, a refresh that ends clean posts your
  forum shop if it has changed, whoever started the refresh. `status` says
  whether the entry is ticked, as `automatic_shop_update`, so a script or an
  agent can know before it refreshes. A session of Path of Exile 2 has no
  forum shop, and `status` has no `automatic_shop_update` there.
- A name that is not in the list is refused, and the answer names those that
  are. An entry that is not enabled is refused too.

### `refresh`

```
acquisition control refresh '{"places": {"names": ["Sale 1"]}}'
```

```
{
    "left_out": 0,
    "matched": 1,
    "matched_nothing": {},
    "places": [
        {"checked":true,"folder":"Shop","id":"a1b2c3d4e5","items":31,"locked":false,"name":"Sale 1","type":"PremiumStash"}
    ],
    "refresh_running": true,
    "then": "status says what follows"
}
```

The tool refreshes the stash tabs and characters that `places` selects, as
**Refresh Selected** does for the rows you have selected in the window. It
does not touch your selection.

- `places` must be given: a tool that acts is told what it acts on. To
  refresh every tab and character, say so with `{"places": {}}`.
- `refresh_running` says whether a refresh is running now, as the same key
  of `status` does: it is `true` when the tool has started one. `matched`,
  `places`, `left_out`, `matched_nothing` and `limit` are as in `tabs`, and
  say which tabs and characters the refresh is of; a row is as it was before
  the refresh. `limit` only limits the rows answered: every place selected is
  refreshed.
- The tool answers as soon as the refresh has started. It does not wait for
  it to end, and does not say how it went: `status` says whether a refresh is
  running, and how the last one ended.
- If `places` selects nothing, nothing is started, and `refresh_running` is
  `false`. That is not a failure.
- `refresh_running` can be `false` although `places` selected something. No
  refresh will end then: Acquisition started none, as for a stash tab that
  the game no longer lists, or the refresh failed at once. The answer says
  `"then": "no refresh runs: status says why"`, and `status` has the reason
  in its `status` line, with `last_refresh` as `failed` where one failed.
- While a refresh is running, no other is started: the tool is refused and
  says that a refresh is running.
- A refresh started here ends as one you start in the window does, the
  [automatic shop update](forum-shop.md) included, as said for `menu` above:
  while **Shop > Automatically update shop** is ticked, a refresh that ends
  clean posts your forum shop if it has changed. `status` says whether the
  entry is ticked, as `automatic_shop_update`.

### `check`

```
acquisition control check '{"places": {"types": ["PremiumStash"]}, "checked": false}'
```

```
{
    "left_out": 0,
    "matched": 2,
    "matched_nothing": {},
    "places": [
        {"checked":false,"id":"0f9e8d7c6b","items":12,"locked":false,"name":"Dump","type":"PremiumStash"},
        {"checked":true,"folder":"Shop","id":"a1b2c3d4e5","items":31,"locked":true,"name":"Sale 1","type":"PremiumStash"}
    ]
}
```

The tool ticks or clears the
[refresh check box](searching.md#the-main-window) of the stash tabs and
characters that `places` selects, as **Check Selected** and **Uncheck
Selected** do for the rows you have selected in the window. You see the check
boxes change. Nothing is fetched.

- `places` and `checked` must both be given. `checked` is `true` to tick the
  boxes and `false` to clear them. To mean every tab and character, say so
  with `{"places": {}}`.
- The argument `checked` is what to write. The key `checked` inside `places`
  is another thing: it selects by what the boxes say now. So
  `{"places": {"checked": false}, "checked": true}` ticks every box that is
  not ticked.
- The answer is what `tabs` answers for the same tabs and characters once the
  boxes are written.
- A tab that is `locked` is [always refreshed](pricing.md#prices-set-in-the-game),
  because it or an item in it has a price. Its box cannot be cleared: its row
  still says `"checked":true`, as for *Sale 1* above.
- The check boxes are saved for the account in that league, as when you tick
  or clear them in the window.

### `items`

```
acquisition control items '{"places": {"names": ["Sale 1"]}, "limit": 2}'
```

```
{
    "items": [
        {"Ar":"244","Ench":"En","Mast":"M","Name":"Dragon Crown Close Helmet","Price":"b/o 3 chaos","Q":"20","id":"a84df7a0…","ilvl":46,"place":"Sale 1","place_id":"a1b2c3d4e5","price_from":"item"},
        {"Lvl":"19","Name":"Iron Will Support","id":"49c607d9…","place":"Sale 1","place_id":"a1b2c3d4e5"}
    ],
    "left_out": 29,
    "matched": 31,
    "matched_nothing": {},
    "notes": []
}
```

The ids are cut short here: an item's id is 64 characters long.

- `matched` is how many items the stash tabs and characters selected hold,
  and `items` has a row for each: place after place in the order `tabs` lists
  them. Without `places` these are all your items in the league.
- With the argument [`search`](#saying-what-the-items-must-match-search) the
  items are those that match it, of the places selected. `notes` is for a
  search that is a trade site link, and is empty otherwise.
- A row has the item's `id`, which is the one the game gives it and what
  `show` takes; the `place` it is in, by the name of the tab or character;
  and `place_id`, which means that tab or character alone in `places`. The
  game gives a few items no id, such as a skill that an item grants in Path
  of Exile 2: such a row has no `id`, and `show` cannot show the item.
- The rest of a row is what the window's item list shows for the item, each
  column under its own heading: `Name`, `Price`, `Q`, `ilvl` and the others
  of the [item table](searching.md#item-table-columns). A column that shows
  nothing for the item is not in its row. Up to three elemental damages are
  in the one `ED`. *Inf* shows only symbols, so no row has it: `show` says them
  in words, as `influences`. *Last Update* is in no row either: it says how long ago
  a price was set, which is another answer at every call.
- `Price` is the [price in force](pricing.md), written as the window writes
  it, with its [type](pricing.md#buyout-types) first: `b/o 5 chaos`,
  `price 3 chaos`, `no price`, `[ignore]`. It is a text, in the currency the
  price names. Acquisition fetches no market rates, so no tool converts
  prices or puts items in the order of their worth.
- `price_from` says where that price comes from, as [`show`](#show) lists
  the sources. A row has it where the item has a price in force, or lies
  where nothing can be listed for sale (`unlistable`).
- `limit`, `left_out` and `matched_nothing` are as in `tabs`.

The items are those Acquisition fetched last. The tool fetches nothing: an
item you moved in the game is where it was until that tab is refreshed.

### `show`

```
acquisition control show '{"id": "a84df7a078daaee8089b209fdb12e99250dad802c54753a23a4752655cba550b"}'
```

```
{
    "items": [
        {"Ar":"244","Ench":"En","Mast":"M","Name":"Dragon Crown Close Helmet","Price":"price 3 chaos","Q":"20","id":"a84df7a0…","ilvl":46,"legacy":["Labyrinth enchantment: has the Labyrinth enchantment \"24% increased Firestorm explosion Area of Effect\""],"place":"Market","place_id":"11ecbfa123","price_from":"note","text":"Item Class: Helmets\nRarity: Rare\nDragon Crown\nClose Helmet\n--------\nQuality: +20% (augmented)\n…"}
    ]
}
```

The answer is the row `items` gives for the item, and with it:

- `price_from` in every case, which says where the price in force
  [comes from](pricing.md#prices-set-in-the-game): `note` (the item's note in
  the game), `item` (a price you set on the item in Acquisition), `tab name`
  (the name of its stash tab in the game), `tab` (a price you set on its tab
  or character in Acquisition), `unlistable` (the item lies where
  [nothing can be listed for sale](pricing.md#items-that-cannot-be-priced)),
  or `none`.
- `legacy`, for a [legacy item](searching.md#legacy-items): a line for each
  reason it can no longer be made in the game.
- `influences`, for an item that has an influence or is synthesised or
  fractured: each in the game's words, such as `Shaper Item` or
  `Fractured Item`. It is what the *Inf* column shows as symbols.
- `text`, the whole item as lines of text, with a line of dashes between its
  sections. For an item that **Copy for PoB** is offered for (equipment,
  flasks and jewels of Path of Exile 1) it is the text that entry copies,
  which is how the game itself copies an item: with its sockets, its item
  level and the kind of each modifier. For any other item, a gem, a map or
  any item of Path of Exile 2 for one, it is what the window's tooltip says,
  and that does not mark which lines are implicit, crafted or fractured. In
  the answer the lines are parted by `\n`, as JSON writes a line break.

An id that no item has is refused. So is a call without `id`.

`items` has two rows in one case: Acquisition can hold an item in two places
until the next refresh has completed, when the tab it left was deleted in the
game. Each row then has the price in force where that copy lies.

### `searches`

```
acquisition control searches
```

```
{
    "searches": [
        {"current":true,"items":212,"name":"Search 1","trade_link":"https://www.pathofexile.com/trade/search/Standard/H4sI…"},
        {"current":false,"items":3,"name":"Rings","trade_link":"https://www.pathofexile.com/trade/search/Standard/H4sI…","trade_link_notes":["The site has no filter \"Priced\"."]}
    ]
}
```

The links are cut short here.

- `searches` has a row for each [search tab](searching.md#the-main-window) of
  the window, in their order there. `name` is the tab's name without the
  number of items behind it, and is what `search` of `items` takes as `tab`.
- `items` is how many of your items match the tab's filters now. The tool
  counts them itself, so a tab has its number here before you have opened it,
  and it is the number `items` answers as `matched` for that tab.
- `current` is `true` for the tab the window shows.
- `trade_link` is the tab's search as a link of the Path of Exile trade site:
  the link [**Export Trade Link**](searching.md#copying-a-search-as-a-trade-site-link)
  copies for the tab, for the league chosen in the list beside that button.
  `trade_link_notes` is in the row when something of the search is not in the
  link, or means something else on the site, and lists it. A session of Path
  of Exile 2 has neither, since the link is of the Path of Exile 1 trade
  site; and no session has them before the game data has loaded.

The tool does not open a tab, and changes none.

## Saying what the items must match: `search`

`items` takes a search in the argument `search`, a JSON object with one of
these keys:

| Key | Value | The items are those that match |
|---|---|---|
| `trade` | a search link of the Path of Exile 1 trade site, or the last part of one | the search the link holds, as [**Import Trade Link**](searching.md#opening-a-trade-site-link) opens it |
| `tab` | the name of a search tab of the window, as `searches` lists it | the filters of that tab, as they are now |

```
acquisition control items '{"search": {"trade": "https://www.pathofexile.com/trade/search/Standard/H4sI…"}, "places": {"types": ["QuadStash"]}}'
```

answers your items in quad tabs that match the search of the link.

- The search is run for this one call, beside the window: no search tab is
  opened, changed or shown, and what you have typed into the search form
  stays as it is.
- A trade link is read as **Import Trade Link** reads it, and nothing is sent
  to the trade site or asked of it. Its league and realm are not read: the
  search runs over your items of the league you have open.
- Not everything a link can ask has a filter in Acquisition, and some things
  are read differently here than on the site;
  [Opening a trade site link](searching.md#opening-a-trade-site-link) lists
  them. `notes` in the answer has a sentence for each such thing in this
  link, where the window shows a message. The items are those that match the
  rest of the link, so read `notes` before you rely on them:

  ```
  "notes": [
      "\"trade_filters.price\" is about a listing on the site and has no meaning here."
  ]
  ```

- A link that cannot be read is refused, with the reason: an older link that
  ends in a short id does not hold its search, and a link of the Path of
  Exile 2 trade site is not opened here. A trade link is also refused until
  the game data has loaded.
- `tab` takes a name exactly. A name that no search tab has is refused, and
  the answer lists the names there are. Of two tabs with the same name the
  first is meant.
- Acquisition takes what you type into the search form after a short pause,
  and a tool that looks does not hurry it: an edit made a moment ago may not
  be in a tab's filters yet, for `tab` here or for a tab's count in
  `searches`.
- A stash tab or character selected that holds no match has no rows; that is
  not a failure. `matched` counts the items that match in the places
  selected.
- One of the two keys is given, not both. A key that is not one of them is
  refused, and the answer names them. Without `search`, or with `{}`, every
  item matches.

## Naming stash tabs and characters: `places`

Every tool that takes stash tabs or characters takes them in one argument,
`places`, which is a JSON object with any of these keys:

| Key | Value | Selects |
|---|---|---|
| `names` | a list of names | the tabs and characters with one of these names. A name is exact, capitals included. Tabs that share a name are all selected |
| `types` | a list of types | the tabs of one of these types, as the game names them and `tabs` lists them; `Character` selects the characters |
| `ids` | a list of ids | the tabs and characters with one of these ids, as `tabs` lists them. An id selects one tab or character |
| `checked` | `true` or `false` | with `true`, what **Refresh checked tabs** fetches; with `false`, the rest |

The values of one key are alternatives, and the keys narrow each other:

```
{"places": {"types": ["QuadStash", "MapStash"], "checked": true}}
```

selects the quad tabs and map tabs that are checked. With `{}` every tab and
character is selected, and so they are without `places` by a tool that looks.
A tool that acts on them, `refresh` or `check`, is refused without `places`.
A list with nothing in it selects nothing. An argument or a key that is `null` counts as left out, for
`places` as for any other argument.

A folder is never selected itself, since nothing is fetched from or stored for
a folder. Its name or its id, or the type `Folder`, selects the tabs in it.

A key that is not one of these, or a value of the wrong kind, is refused, and
the answer names the keys there are.
