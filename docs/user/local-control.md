# Local control: a command line and an MCP server

*New in 0.20*, from 0.20.0-beta.3 on. An earlier Acquisition, the first two
betas of 0.20 among them, has no local control: there `acquisition control`
starts the application, or says that it is running already.

Acquisition can let another program on your computer look at it and drive it
while it runs: a command you type or script, or an AI agent's client. The
program asks the Acquisition window you have open; it does not log in, fetch
or store anything itself. It works only while

- Acquisition is running,
- you are logged in, so the main window is open, and
- **Settings → Allow local control** is ticked.

In any other case the program says in one sentence that nothing answers.

**Setting it up for an AI agent, in short:**

1. Start Acquisition, 0.20 or later, and log in.
2. Tick **Settings → Allow local control**, after reading
   [Before you allow it](#before-you-allow-it).
3. Find the full path of [the program](#where-the-program-is) and check that
   it answers: `acquisition control status`.
4. Add the server to your agent's client
   ([the MCP server](#for-an-ai-agent-the-mcp-server)). In Claude Code, for
   one: `claude mcp add acquisition -- /path/to/acquisition mcp`.
5. Start the client again if it was running, and ask it something: *what is
   in my tab Sale 1 that has no price yet?*

[For AI agents](agents.md) is a page for the agent itself to read.

There are two ways in, with the same tools behind both:

- `acquisition control <tool>` calls one tool and prints what it answers:
  see [The command line](#the-command-line).
- `acquisition mcp` serves the tools to an AI agent's client:
  see [For an AI agent: the MCP server](#for-an-ai-agent-the-mcp-server).

Tools are of two kinds. One that *looks* changes nothing in the window: not
your search, your selection or the tab you are on. One that *acts* does
something you could do in the window yourself, and you see it happen.

## Before you allow it

- **What a tool answers is read by whoever called it.** If that is an AI
  agent, the answer goes to the agent's model and so to its provider: your
  account name, your items and their prices. No tool answers with your login
  token, your POESESSID or a line of the log.
- **A refresh can post your forum shop.** A refresh a tool starts ends as one
  you start in the window does. While **Shop → Automatically update shop** is
  ticked, a refresh that ends clean posts your
  [forum shop](forum-shop.md#publishing) if it has changed, whoever started
  it. The tool `status` says whether the entry is ticked, as
  `automatic_shop_update`. No tool posts the shop itself, changes a price or
  touches the POESESSID.
- **A tool can replace the filters of a search tab, and close one.**
  `open_search` gives a [search tab](searching.md#search-tabs) of the window
  the filters it is called with. If a tab has the name it is given, that
  tab's own filters are replaced; a name that no tab has makes a new tab and
  changes no other. `close_search` closes the tab it is given the name of.
  Neither asks you first, as the window does not when you close a tab
  yourself, and Acquisition keeps the earlier filters and a closed search
  nowhere.
- **Only programs that run as you, on this computer, can reach it.**
  Acquisition opens no network port for it.

## Allowing it

**Settings → Allow local control** is off until you tick it, and stays as you
left it for the next start. It is one setting for the data directory, whoever
logs in. While it is on, the right of the status bar says **Local control
on**, and names the tool that was called last.

While it is on, Acquisition keeps a folder `control` in the
[data directory](getting-started.md#where-your-data-lives) with one file,
`socket`, in it, which is how the other program finds the window that uses
that directory. Acquisition makes the folder itself and lets only your own
user into it, because on some systems, macOS among them, a socket file's own
permissions keep nobody out. On Windows there is no folder and no file:
Acquisition listens on a named pipe, named after the data directory.

If it cannot be switched on, the entry stays unticked and the status bar says
why for half a minute, *Local control could not be started:* and the reason;
the log has it too. The same holds at a login where it was left on and cannot
start: it is then off until you tick the entry again. One reason is a long
path: except on Windows, the system limits the path of a socket to about a
hundred bytes, and the socket's path is the data directory's with
`/control/socket` after it.

## Where the program is

Both ways in are Acquisition's own program, started with `control` or `mcp`
as its first word. An agent's client, and a script, need its full path:

| System | The program |
|---|---|
| Windows | `acquisition.exe` in the folder Acquisition was installed to. That is `%LOCALAPPDATA%\Programs\acquisition` unless you chose another folder or installed for all users |
| macOS | `acquisition.app/Contents/MacOS/acquisition`, inside the application: `/Applications/acquisition.app/Contents/MacOS/acquisition` if you dragged it to *Applications* |
| Linux | The AppImage file itself, such as `~/Applications/acquisition-0.20.0-x86_64.AppImage`. Its name has the version in it, so the path changes with each update: a link with a fixed name, such as `~/bin/acquisition`, that you point at the new file saves changing every script and client |

The examples on this page write `acquisition` for it.

`control` or `mcp` must be the first word after the program, and `--data-dir`
comes after it. If Acquisition was started with `--data-dir`, give the command
the same directory:

```
acquisition control status --data-dir /path/to/dir
```

A `control` or `mcp` that follows an option, and a mistyped one, is refused:
Acquisition says where the two words go and ends with exit status 2, and no
window opens.

## The command line

```
acquisition control status
```

```
{
    "account": "YourAccount#1234",
    "automatic_shop_update": false,
    "items_loaded": true,
    "last_refresh": "clean",
    "last_refresh_ended": "2026-12-30T10:11:12Z",
    "league": "Standard",
    "realm": "pc",
    "refresh_running": false,
    "status": "Ready: Received 12 stash tabs"
}
```

`acquisition control` alone lists the tools, with what each does and takes
in a few sentences. A tool's arguments, where it takes any, follow it as one
JSON object, quoted so that the shell passes it as one word.

The tool `help` says one tool or one argument in full, and is answered also
while Acquisition is not running:

```
acquisition control help '{"topic": "items"}'
acquisition control help '{"topic": "places"}'
```

`places` is a tool and an argument of one name, and the one topic says both:
the tool, and under it the argument in full, with every key.

One topic more, `filters`, lists every filter a
[search](#filters-of-your-own-filters) can ask. That one is answered by the
Acquisition that is running, since the item types it lists are those of the
game data Acquisition has loaded:

```
acquisition control help '{"topic": "filters"}'
```

**Quoting the arguments.** The examples on this page are written for a shell
of Linux or macOS, with the JSON in single quotes. On Windows, where the
help of `acquisition control` shows the same three forms:

| Shell | Write |
|---|---|
| Command Prompt (`cmd.exe`) | `acquisition control help "{\"topic\": \"items\"}"` |
| Windows PowerShell 5.1, and PowerShell before 7.3 | `acquisition control help '{\"topic\": \"items\"}'` |
| PowerShell 7.3 or later | As on Linux and macOS: `acquisition control help '{"topic": "items"}'` |

**On Windows the program has no console window of its own.** Typed at a
prompt it prints nothing: run it with its output piped or sent to a file, as
an agent or a script does.

```
acquisition control status | more
```

**Wait for the stored items.** Right after a start Acquisition still reads
the stash tabs, characters and items it stored, which takes some seconds on a
large account. The tools answer from the login on, and until the load has
ended `items_loaded` is `false`, `places` and `items` list nothing, and
`refresh` is refused. A script that starts with Acquisition waits for
`items_loaded` to be `true`: `status` with [`wait`](#status) answers when it
is.

**What comes back.** A tool that answers prints one JSON object (`help`
prints text). A tool that cannot do what was asked says why in a sentence,
not in JSON. The text is UTF-8.

| Exit status | Meaning | Printed on |
|---|---|---|
| 0 | The tool answered | standard output |
| 1 | The tool answered that it could not do what was asked | standard output |
| 2 | The command line is not understood, or names no such tool | standard error |
| 3 | Nothing answers for the data directory | standard error |
| 4 | Acquisition took the call and did not answer it | standard error |

The command waits two seconds for Acquisition to take the call and thirty for
its answer. A tool that acts answers as soon as it has started what was
asked, so no call waits for a refresh unless it asks to, with
[`wait`](#status), and then for 25 seconds at most. A call that was taken
and not answered, in that time or because Acquisition was closed or the
control switched off meanwhile, ends with status 4 and a sentence that says
which. Whether it was done is then not known: look (`status`, `places`)
before you ask again.

A tool refuses an argument it does not have (*status has no argument `tab`:
it takes `wait`*), so a mistyped name is not passed over.

## For an AI agent: the MCP server

`acquisition mcp` is the same tools as a
[Model Context Protocol](https://modelcontextprotocol.io/) server on its
standard input and output. An agent's client starts it and may do so before
Acquisition is running: the server lists its tools at once, and each call is
passed to the Acquisition that is running then.

Most clients read this form; put it where yours keeps its servers, with the
full path of [the program](#where-the-program-is):

```json
{
  "mcpServers": {
    "acquisition": {
      "command": "/Applications/acquisition.app/Contents/MacOS/acquisition",
      "args": ["mcp"]
    }
  }
}
```

On Windows the path's backslashes are doubled, as JSON asks:
`"C:\\Users\\you\\AppData\\Local\\Programs\\acquisition\\acquisition.exe"`.
Add `"--data-dir", "/path/to/dir"` to the arguments, after `"mcp"`, if
Acquisition runs on another data directory than its own.

What the client gets:

- **Tools, and nothing else.** The server offers no resources and no prompts.
  Each tool says whether it only reads (`readOnlyHint`): true for the tools
  that look, false for `refresh`, `check`, `open_search` and
  `close_search`. A client can use that to ask you before a tool that acts.
- **Instructions that name each tool.** Some clients give an agent the
  server's instructions and the names of the tools when a session starts, and
  a tool's description only once the agent asks for that tool. So the
  instructions say of each tool, in a clause, what it is for.
- **Short descriptions.** A client sends an agent the whole list of tools,
  whether the agent uses one or not, so the list says each tool and argument
  in a few sentences: what it does, what it changes, what it takes. What must
  be known before a tool is used, such as that a refresh can post your forum
  shop, is in that short text. The rest, every key of an answer and the rarer
  cases, the agent asks the tool `help` for when it needs it.
- **An answer also when Acquisition is not running.** The list of tools and
  `help` are answered by the server itself. Any other call then answers, as
  a tool's error and not as a failure of the server, that nothing answers
  for the data directory; so does `help` with the topic `filters`.
- **The protocol's revisions 2026-07-28 and 2025-11-25.** A client that
  opens with `initialize` is answered in the second.
- **Answers in the order they are ready.** The server makes each call as it
  reads it and answers each when Acquisition has: a call that waits (`wait`)
  keeps no other call behind it, and two answers can come in the other order
  than their calls, each with the `id` of its call.

A call waits thirty seconds for Acquisition's answer, as on the command line.

## A first session

What a script or an agent typically does, here on the command line:

```
acquisition control status
```

says who is logged in, and whether the stored items are loaded and a refresh
is running. Then

```
acquisition control places '{"places": {"checked": true}}'
```

lists the stash tabs and characters that **Refresh checked tabs** fetches,
each with its `id`.

```
acquisition control items '{"search": {"tab": "Rings"}, "limit": 20}'
```

answers the first twenty items that match the search tab *Rings* of the
window, and how many match in all; `searches` lists those tabs.

```
acquisition control items '{"items": {"item_level": {"min": 75}, "corrupted": true, "price": false}}'
```

answers the corrupted items of level 75 or more that have no price: the
argument `items` asks what a row says, under the row's own keys. A row has
the item's `id`, and

```
acquisition control items '{"items": {"id": "a84df7a078daaee8089b209fdb12e99250dad802c54753a23a4752655cba550b"}, "detail": "full"}'
```

answers that item in full. To bring a tab up to date first:

```
acquisition control refresh '{"places": {"name": "Sale 1"}, "wait": 25}'
```

With `wait`, `refresh` answers when the refresh has ended, and says how
(`last_refresh`). A refresh that takes longer than the 25 seconds a call can
wait is answered with `"refresh_running": true`: `status` with
[`wait`](#status) then follows it to its end.

With an agent you ask for the same in words: *what is in my tab Sale 1 that
has no price yet?*, or *which of my rings have 30 or more cold resistance?*
The agent calls `items` and reads the rows: the first asks what a row says
(`{"items": {"price": false}, "places": {"name": "Sale 1"}}`), the second a
modifier, which takes a [search](#saying-what-the-items-must-match-search).
The search can be filters the agent writes itself, one of the window's
search tabs, or a trade site link. One thing bounds what it can
do: Acquisition fetches no market rates, so no tool says what an item is
worth.

## The tools

| Tool | Kind | What it answers |
|---|---|---|
| `status` | looks | who is logged in (account, realm, league), what the status bar says, whether a refresh is running, and how the last refresh of this run ended: `clean`, `completed, <n> skipped`, `failed`, or `none` (a **Fetch tabs list** counts as a refresh here), and when, in UTC (`last_refresh_ended`, left out where none has ended), which tells a refresh just asked for from one before it; whether Acquisition has loaded what it stored (`items_loaded`); and whether **Shop → Automatically update shop** is ticked (`automatic_shop_update`). With `wait` the answer comes when no refresh is running |
| `places` | looks | the stash tabs and characters Acquisition knows in the league, or those its argument `places` selects, a row for each, with the keys that argument takes |
| `refresh` | acts | refreshes the stash tabs and characters its argument `places` selects, or with `lists_only` fetches the lists of them alone, and says whether a refresh then runs, or with `wait` how it ended; refused while one is running already |
| `check` | acts | ticks or clears the refresh check box of the stash tabs and characters its argument `places` selects, and answers their rows as `places` does |
| `items` | looks | the items Acquisition holds in the league, or those its argument `items` selects by what their rows say, those in the stash tabs and characters its argument `places` selects, or those that match what its argument `search` asks, a row for each; with `detail`, each with the whole item as text |
| `searches` | looks | the search tabs of the window: the name of each, its filters as Acquisition stores them, which `search` takes too, how many items match it, which one is shown, and its search as a trade site link |
| `open_search` | acts | gives a search tab of the window the filters its argument `search` asks, and shows it: the tab its argument `name` names, whose earlier filters are then gone, or a new tab of that name |
| `close_search` | acts | closes the search tab of the window that its argument `name` names, for good, and says which tabs are left |
| `help` | looks | one tool or one argument in full, named by its argument `topic`; without it, the topics. Answered without Acquisition. With the topic `filters`, every filter a search can ask, which the running Acquisition answers |

### `status`

[The command line](#the-command-line) shows what `status` answers. It takes
one argument, `wait`:

```
acquisition control status '{"wait": 25}'
```

- `wait` is a whole number of seconds from 0 to 25. The answer is then held
  until Acquisition is idle, which is when it has loaded what it stored and
  no refresh is running, or until the seconds have passed, whichever is
  first. Where Acquisition is idle already the answer comes at once, as it
  does with 0 and without `wait`.
- The answer is what `status` always answers, read when it is given. So
  `refresh_running` and `items_loaded` say how the wait ended: idle, or with
  the time up.
- This is how a refresh is followed: one call with `wait`, made again while
  `refresh_running` is `true`. A large refresh takes minutes, which is
  several such calls. `last_refresh` then says how it ended, and
  `last_refresh_ended` when: a time later than your call of `refresh` is of
  that refresh, and not of one before it.
- 25 seconds is the most because a call waits thirty for its answer. Any
  other value is refused.
- Other calls are answered while one waits.
- If Acquisition is closed, or **Settings → Allow local control** is
  unticked, while a call waits, the call gets no answer: it ends as any call
  does whose connection closed.

### `places`

```
acquisition control places '{"places": {"name": "Sale 1"}}'
```

```
{
    "left_out": 0,
    "matched": 1,
    "matched_nothing": {},
    "places": [
        {"checked":true,"colour":"7c5436","fetched":"2026-12-30T10:11:12Z","folder":"Shop","id":"a1b2c3d4e5","index":4,"items":31,"kind":"stash","locked":true,"name":"Sale 1","public":true,"type":"PremiumStash"}
    ]
}
```

The tool lists stash tabs and characters. It has the name of
[the argument](#naming-stash-tabs-and-characters-places) that selects them,
here and in every tool that takes them, because the two have the same keys:
what a row says, the argument can ask for. In version 0.20 the tool was
named `tabs`.

The answer is one JSON object, with each row on a line of its own.

- `matched` is how many stash tabs and characters were selected, and `places`
  in the answer has a row for each: the tabs by their position in the stash,
  then the characters by name. The order is the same at every call.
- A row says what Acquisition knows of the tab or character, each thing
  under a key of its own. [The keys](#what-a-row-says-and-places-asks) are
  listed below, with the argument `places`, since they are the same: whatever
  a row says, `places` can ask for.
- A key that says nothing of the tab or character is left out. The row of a
  character has no `type`, `index`, `colour` or `public`, and that of a tab
  no `class` or `level`; that of a tab that is in no folder has no `folder`,
  and that of a tab or character whose items were never fetched has no
  `fetched`.
- A row's `id` is the one the game gives the tab or the character: ten
  characters for a stash tab, sixty-four for a character. Two tabs can have
  one name, and never one id: use it in `places` to mean that tab and no
  other.
- At most 100 rows are answered, or as many as the argument `limit` says:
  `{"limit": 500}`. `left_out` says how many rows that kept back. `matched`
  counts them all the same, so `{"limit": 0}` only counts. `limit` is a whole
  number of 0 or more; anything else is refused.
- The argument `offset` passes over that many rows before the first one
  answered. *New in 0.21.* The rows are in the same order at every call, so
  an answer whose `left_out` is not 0 is gone on from: `{"offset": 100}`
  answers the rows after the first hundred, and `left_out` is then how many
  there are after those. `offset` is a whole number of 0 or more.
- `matched_nothing` holds the texts you asked for that no tab or character
  has, under the argument and the key you asked them by:
  `{"places": {"name": ["Sale 9"]}}`. That is not a failure. It is `{}` where
  every text matched. *Changed in 0.21:* in version 0.20 the keys stood in
  it without the argument, as `{"name": ["Sale 9"]}`.

Acquisition knows the tabs and characters of the lists it fetched last
(**Tabs → Fetch tabs list**, which is [`refresh`](#refresh) with
`lists_only`, or any refresh). A row's `fetched` says when the items of that
tab or character were fetched, which is how old they are; nothing says when
the lists were.

### `refresh`

```
acquisition control refresh '{"places": {"name": "Sale 1"}}'
```

```
{
    "left_out": 0,
    "matched": 1,
    "matched_nothing": {},
    "places": [
        {"checked":true,"colour":"7c5436","fetched":"2026-12-29T18:40:05Z","folder":"Shop","id":"a1b2c3d4e5","index":4,"items":29,"kind":"stash","locked":true,"name":"Sale 1","public":true,"type":"PremiumStash"}
    ],
    "refresh_running": true,
    "then": "status with wait answers when the refresh has ended"
}
```

The tool refreshes the stash tabs and characters that `places` selects, as
**Refresh Selected** does for the rows you have selected in the window. It
does not touch your selection.

- `places` must be given, unless the call says `lists_only` (below): a tool
  that acts is told what it acts on. To refresh every tab and character, say
  so with `{"places": {}}`.
- `{"places": {}}` does what **Tabs → Refresh all tabs** does: it fetches the
  list of your stash tabs and the list of your characters, and the items of
  every tab and character they name, also of one that is new in the game.
  With any key, `places` selects among the tabs and characters Acquisition
  knows, which the tool `places` lists, and no other is refreshed: one that
  is new is not among them until `{"places": {}}` or `lists_only` has fetched
  the lists.
- `refresh_running` says whether a refresh is running when the tool
  answers, as the same key of `status` does: it is `true` when the tool has
  started one. `matched`,
  `places`, `left_out`, `matched_nothing` and `limit` are as in the tool
  `places`, and
  say which tabs and characters the refresh is of. A row is the tab or
  character as it is when the tool answers. `limit` only limits the rows
  answered: every place selected is refreshed.
- Without `wait` the tool answers as soon as the refresh has started. It
  does not wait for it to end, and does not say how it went. Nothing is
  fetched yet, so a row is as it was before the refresh, as in the answer
  above: `fetched` is the time of the refresh before this one, and a tab or
  character that is new has no row.
- With `wait`, a whole number of seconds from 0 to 25, the tool starts the
  refresh and holds its answer until the refresh has ended, or until the
  seconds have passed, whichever is first:

  ```
  acquisition control refresh '{"places": {"name": "Sale 1"}, "wait": 25}'
  ```

  ```
  {
      "last_refresh": "clean",
      "last_refresh_ended": "2026-12-30T10:11:12Z",
      "left_out": 0,
      "matched": 1,
      "matched_nothing": {},
      "places": [
          {"checked":true,"colour":"7c5436","fetched":"2026-12-30T10:11:12Z","folder":"Shop","id":"a1b2c3d4e5","index":4,"items":31,"kind":"stash","locked":true,"name":"Sale 1","public":true,"type":"PremiumStash"}
      ],
      "refresh_running": false
  }
  ```

  Where the refresh has ended, the answer says how and when, as
  [`status`](#status) does: `last_refresh` and `last_refresh_ended`. The
  rows are read then too, so a row is the tab as the refresh fetched it,
  with its new `fetched` and `items`, and `{"places": {}}` has the rows of
  the tabs and characters the refresh newly listed. Where the time was up
  first, `refresh_running` is `true`, a row is as far as the refresh had
  come, and `then` says how to go on: call `status` with `wait`, again while
  its `refresh_running` is `true`. So a refresh is asked for and followed
  without asking `status` over and over. A refusal comes at once, whatever
  `wait` says.
- If the keys of `places` select nothing, nothing is started, and
  `refresh_running` is `false`. That is not a failure.
- `refresh_running` can be `false` although `places` selected something,
  with no `last_refresh` beside it.
  Then no refresh is running and none is to be waited for: Acquisition
  started none, as for a stash tab that the game no longer lists, or the
  refresh failed at once. The answer says
  `"then": "no refresh runs: status says why"`, and `status` has the reason
  in its `status` line, with `last_refresh` as `failed` where one failed.
- While a refresh is running, no other is started: the tool is refused and
  says that a refresh is running.
- While Acquisition still loads what it stored, right after its start, the
  tool is refused too, and no refresh is kept for later: call it again once
  `status` says `items_loaded` is `true`.
- A refresh started here [can post your forum shop](#before-you-allow-it):
  `status` says whether **Shop → Automatically update shop** is ticked, as
  `automatic_shop_update`.

With `lists_only` in the place of `places`, the tool fetches the list of your
stash tabs and the list of your characters and nothing else, as **Tabs →
Fetch tabs list** does:

```
acquisition control refresh '{"lists_only": true}'
```

```
{
    "refresh_running": true,
    "then": "status with wait answers when the refresh has ended"
}
```

- This is how a stash tab or a character that is new in the game comes to be
  known: `places` lists it afterwards. What a row of `places` says from the
  lists, such as a tab's name and its folder, is brought up to date. No
  tab's or character's items are fetched.
- The answer has no rows, since the call is of no tab or character. `places`
  says whose items to fetch, so a call that gives both is refused, also with
  `{}` for `places`. `"lists_only": false` is as a call without it.
- Everything else is as above: the tool answers at once, or with `wait` when
  the lists are fetched; `status` with `wait` follows it as it follows any
  refresh; it is refused while a refresh is running or
  Acquisition still loads what it stored; and it
  [can post your forum shop](#before-you-allow-it).

So the three entries of the **Tabs** menu that start a refresh are each a
call of `refresh`:

| Entry of the Tabs menu | Arguments of `refresh` |
|---|---|
| Fetch tabs list | `{"lists_only": true}` |
| Refresh checked tabs | `{"places": {"checked": true}}` |
| Refresh all tabs | `{"places": {}}` |

No tool triggers an entry of the window's menus by its name: no entry of the
**Shop** menu and none of the POESESSID can be reached through local control.

### `check`

```
acquisition control check '{"places": {"type": "PremiumStash"}, "checked": false}'
```

```
{
    "left_out": 0,
    "matched": 2,
    "matched_nothing": {},
    "places": [
        {"checked":false,"colour":"638000","fetched":"2026-12-29T18:40:05Z","id":"0f9e8d7c6b","index":2,"items":12,"kind":"stash","locked":false,"name":"Dump","public":false,"type":"PremiumStash"},
        {"checked":true,"colour":"7c5436","fetched":"2026-12-30T10:11:12Z","folder":"Shop","id":"a1b2c3d4e5","index":4,"items":31,"kind":"stash","locked":true,"name":"Sale 1","public":true,"type":"PremiumStash"}
    ]
}
```

The tool ticks or clears the
[refresh check box](searching.md#refresh-check-boxes) of the stash tabs and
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
- The answer is what `places` answers for the same tabs and characters once
  the boxes are written.
- A tab that is `locked` is [always refreshed](pricing.md#tabs-that-are-always-refreshed),
  because it or an item in it has a price. Its box cannot be cleared: its row
  still says `"checked":true`, as for *Sale 1* above.
- The check boxes are saved for the account in that league, as when you tick
  or clear them in the window.

### `items`

```
acquisition control items '{"places": {"name": "Sale 1"}, "limit": 2}'
```

```
{
    "items": [
        {"armour":244,"category":"Helmets","crafted":true,"enchanted":true,"id":"a84df7a0…","item_level":46,"name":"Dragon Crown Close Helmet","place":"Sale 1","place_id":"a1b2c3d4e5","price":"b/o 3 chaos","price_from":"item","quality":20,"rarity":"Rare"},
        {"category":"Support Gems","gem_level":19,"id":"49c607d9…","name":"Iron Will Support","place":"Sale 1","place_id":"a1b2c3d4e5"}
    ],
    "left_out": 29,
    "matched": 31,
    "matched_nothing": {},
    "notes": []
}
```

The ids are cut short here: an item's id is 64 characters long.

- `matched` is how many items the stash tabs and characters selected hold,
  and `items` has a row for each: place after place in the order the tool
  `places` lists them. Without `places` these are all your items in the
  league.
- With the argument [`items`](#selecting-items-by-what-their-rows-say-items)
  the items are those whose rows say what it asks, under the row's own keys:
  `{"items": {"item_level": {"min": 75}, "corrupted": true, "price": false}}`
  is the corrupted items of level 75 or more that have no price. *New in
  0.21.* It is the first thing to reach for.
- With the argument [`search`](#saying-what-the-items-must-match-search) the
  items are those that match it: a search asks what no row says, such as
  modifiers, sockets and requirements. `notes` is for a search that is a
  trade site link, and is empty otherwise.
- `items`, `places` and `search` narrow each other: an item is answered that
  all those given select.
- A row has the item's `id`, which is the one the game gives it; the `place`
  it is in, by the name of the tab or character; and `place_id`, which means
  that tab or character alone in `places`. The game gives a few items no id,
  such as a skill that an item grants in Path of Exile 2: such a row has no
  `id`.
- The rest of a row is what the window's item list shows for the item, each
  column of the [item table](searching.md#item-table-columns) under a key of
  its own, [listed below](#the-keys-of-an-items-row): a word where the
  window's heading is short, such as `quality` for *Q*. In version 0.20 the
  keys were the headings themselves.
- A key that says nothing of the item is not in its row: a ring's row has no
  `armour`, and that of an item that is not corrupted has no `corrupted`.
- `price` is the [price in force](pricing.md), written as the window writes
  it, with its [type](pricing.md#buyout-types) first: `b/o 5 chaos`,
  `price 3 chaos`, `no price`, `[ignore]`. It is a text, in the currency the
  price names. Acquisition fetches no market rates, so no tool converts
  prices or puts items in the order of their worth.
- `price_from` says where that price comes from: the table below lists the
  sources. A row has it where the item has a price in force, or lies where
  nothing can be listed for sale (`unlistable`).
- `limit`, `offset` and `left_out` are as in `places`:
  `{"limit": 100, "offset": 100}` answers the second hundred of the items.
- `matched_nothing` holds the texts asked for that nothing has, under the
  argument and the key they were asked by: under `places` those that no tab
  or character has, and under `items` those that no item has, as in
  `{"places": {"name": ["Sale 9"]}, "items": {"category": ["Quivers"]}}`.
  That is not a failure, and it is `{}` where every text matched.
- With `"detail": "full"` each row also has the item as `text`, and `legacy`
  and `influences` where it has them: see
  [An item in full](#an-item-in-full-detail). Such an answer has at most 10
  rows unless `limit` says how many.

The items are those Acquisition fetched last. The tool fetches nothing: an
item you moved in the game is where it was until that tab is refreshed.

#### Selecting items by what their rows say: `items`

*New in 0.21.* The argument `items` is a JSON object whose keys are the keys
of an item's row, [listed below](#the-keys-of-an-items-row). It is read as
[`places`](#naming-stash-tabs-and-characters-places) is, by the same rule:

```
acquisition control items '{"items": {"category": ["Rings", "Amulets"], "item_level": {"min": 80}, "price": false}}'
```

answers your rings and amulets of item level 80 or more that have no price.

- A text key takes one exact text or a list of alternatives, a number key
  `{"min": 1, "max": 9}` with either or both, and any key `true` or `false`:
  whether the row says it. `{"price": false}` is the items without a price,
  `{"quality": true}` those that have a quality, and `{"corrupted": false}`
  those that are not corrupted.
- The keys narrow each other, and narrow with `places` and `search`. With
  `{}`, or without `items`, every item is meant.
- Every key of a row can be asked but `mods`, which a row has only for what
  a search asks. A text key asks the whole text a row says:
  `{"price": "b/o 3 chaos"}` is the items with exactly that price, and
  `{"name": "Chaos Orb"}` those of that name. For a part of a name, or a
  price above an amount, use a search.
- `legacy` and `influences` can be asked too, whether or not the answer has
  `detail`: `{"legacy": true}` is your [legacy items](legacy-items.md), and
  `{"influences": "Shaper Item"}` the items of that influence. `text` cannot
  be asked.
- `id` is a text key as any other: `{"items": {"id": "a84df7a0…"}}` means
  one item, by the `id` its row says, and a list of ids several,
  `{"items": {"id": ["a84df7a0…", "49c607d9…"]}}`. The rows come place
  after place, not in the order of the list. An item whose row has no `id`
  answers to nothing asked of `id` but `false`.
- A text asked for that no item has is not a failure: it is listed under
  `matched_nothing`, as `{"items": {"id": ["0000"]}}`, and the other items
  are answered. That means no item Acquisition holds in the league has the
  text, wherever it lies and whatever the search asks: an item that `places`
  or `search` leaves out is held all the same, and its texts are not listed.
- A key that no row has, or a value of the wrong kind, is refused, and the
  answer names the keys there are and how each is written.
- What a row does not say takes a
  [search](#saying-what-the-items-must-match-search): a modifier and its
  number, sockets and links, requirements, a part of a name. So does a
  search tab of the window or a trade site link, and a search is what
  [`open_search`](#open_search) takes.

#### The keys of an item's row

| Key | Kind | What it says | Column of the window |
|---|---|---|---|
| `id` | text | the item's id as the game gives it; left out for an item the game gives none | |
| `place`, `place_id` | text | the stash tab or character the item is in: its name, and its id as `places` takes it | |
| `container` | text | where on its character the item is, when it is neither worn nor carried: `guardian`, `wickerman` or `skills` (the skill gems of a Path of Exile 2 character). Left out for every other item | what the window adds after the name, as *(Guardian)* |
| `name` | text | the item's name and base type | Name |
| `rarity` | text | `Normal`, `Magic`, `Rare`, `Unique` or `Unique (Foil)`: the words the filter `type_filters.rarity` takes. Left out for an item that has no rarity, such as a gem or a currency item | the colour of the name |
| `category` | text | the item's class, such as `Rings` or `Body Armours`: a choice of the filter `type_filters.category`, as its list spells it. Left out for an item whose base type the game data does not have | |
| `price` | text | the price in force, as above | Price |
| `price_from` | text | where that price comes from: `note` (the item's note in the game), `item` (a price you set on the item in Acquisition), `tab name` (the name of its stash tab in the game), `tab` (a price you set on its tab or character in Acquisition), or `unlistable` (the item lies where [nothing can be listed for sale](pricing.md#items-that-cannot-be-priced)). See [Prices set in the game](pricing.md#prices-set-in-the-game). Left out for an item without a price | |
| `quality` | number | quality, of whichever kind the item has: a catalyst's and a map's too | Q |
| `stack_size` | number | how many are in the stack: `5` where the window shows `5/40`. The size the stack can have is in the item's `text`, with `detail` | Stack |
| `corrupted` | flag | the item is corrupted | Corr |
| `crafted` | flag | the item has a crafted modifier | Mast |
| `enchanted` | flag | the item is enchanted | Ench |
| `physical_damage`, `chaos_damage` | text | the damage, as `5-9` | PD, CD |
| `elemental_damage` | text | up to three elemental damages, parted by a comma: `8-14, 3-5` | the three ED |
| `attacks_per_second` | number | attacks per second | APS |
| `dps`, `physical_dps`, `elemental_dps`, `chaos_dps` | number | damage per second: in all, physical, elemental and chaos | DPS, pDPS, eDPS, cDPS |
| `crit_chance` | number | critical strike chance in per cent: `5` where the window shows `5.00%` | Crit |
| `armour`, `evasion`, `energy_shield` | number | armour, evasion rating and energy shield | Ar, Ev, ES |
| `block_chance` | number | chance to block in per cent: `26` where the window shows `26%` | B |
| `gem_level` | number | a gem's level | Lvl |
| `item_level` | number | item level | ilvl |
| `mods` | object | for a search that asks for modifiers: under each modifier's name, the number the item has of it. See below | |

- Every key but `mods` is a key of the argument
  [`items`](#selecting-items-by-what-their-rows-say-items), by its kind:
  `{"items": {"rarity": "Rare"}}`. Where a filter of the search form asks
  what a row says, a [search](#filters-of-your-own-filters) asks it under
  the same key: `{"search": {"filters": {"rarity": "Rare"}}}`.
- A flag is `true`, or the key is not in the row: no row says `false`, and
  `{"corrupted": false}` of `items` selects the rows without the key.
- A number is a number, as in `"quality":20`. A chance the window shows
  with `%` is the number before it, and a stack the window shows with the
  size it can have, `5/40`, is the number before the `/`, so
  `{"items": {"stack_size": {"min": 10}}}` selects the stacks of ten and
  more. Where what the window shows under the column is no number, the row
  has that text, which is within no bounds.
- A text is what the window shows.
- *Inf* shows only symbols, so a plain row says nothing for it: a row
  [in full](#an-item-in-full-detail) says them in words, as `influences`,
  and that is the key the argument `items` asks them by, with or without
  `detail`. *Last Update* is in no row: it says how long ago a price was
  set, so it would differ from one call to the next.
- `mods` is in a row where the search asks for modifiers by name, with the
  [stat filters](mods-and-pseudomods.md#the-stat-filters) (`mods` of
  `filters`, the stats of a trade link, or those of a search tab):

  ```
  acquisition control items '{"search": {"filters": {"mods": {"+# to maximum Life": {"min": 60}}}}}'
  ```

  ```
  {"category":"Belts","id":"5d421bd8…","item_level":80,"mods":{"+# to maximum Life":69},"name":"Sol Buckle Chain Belt","place":"Sale 1","place_id":"a1b2c3d4e5","rarity":"Rare"}
  ```

  Under the name of each modifier asked for is the number the item has of
  it, which is the number the filter compared. A modifier is there once,
  whatever group it is in and whether its row gives a range, so
  `{"mod": "+# to maximum Life"}` in a group of the type `if` asks for the
  number and leaves no item out. A modifier the item lacks is not there, and
  an item with none of them has no `mods`. The window has no column for
  these. *New in 0.21.*

#### An item in full: `detail`

```
acquisition control items '{"items": {"id": "a84df7a078daaee8089b209fdb12e99250dad802c54753a23a4752655cba550b"}, "detail": "full"}'
```

```
{
    "items": [
        {"armour":244,"category":"Helmets","crafted":true,"enchanted":true,"id":"a84df7a0…","item_level":46,"legacy":["Labyrinth enchantment: has the Labyrinth enchantment \"24% increased Firestorm explosion Area of Effect\""],"name":"Dragon Crown Close Helmet","place":"Sale 1","place_id":"a1b2c3d4e5","price":"b/o 3 chaos","price_from":"item","quality":20,"rarity":"Rare","text":"Item Class: Helmets\nRarity: Rare\nDragon Crown\nClose Helmet\n--------\nQuality: +20% (augmented)\n…"}
    ],
    "left_out": 0,
    "matched": 1,
    "matched_nothing": {},
    "notes": []
}
```

*New in 0.21.* `"detail": "full"` adds to each row of the answer what is
long, and what a plain row leaves out for that reason:

- `text`, the whole item as lines of text, with a line of dashes between its
  sections. For an item that **Copy for PoB** is offered for (equipment,
  flasks and jewels of Path of Exile 1) it is the text that entry copies,
  which is how the game itself copies an item: with its sockets, its item
  level and the kind of each modifier. For any other item, a gem, a map or
  any item of Path of Exile 2 for one, it is what the window's tooltip says,
  and that does not mark which lines are implicit, crafted or fractured. In
  the answer the lines are parted by `\n`, as JSON writes a line break.
- `legacy`, for a [legacy item](legacy-items.md): a line for each
  reason it can no longer be made in the game.
- `influences`, for an item that has an influence or is synthesised or
  fractured: each in the game's words, such as `Shaper Item` or
  `Fractured Item`. It is what the *Inf* column shows as symbols.

`legacy` and `influences` are keys of the argument
[`items`](#selecting-items-by-what-their-rows-say-items) with or without
`detail`: `{"items": {"legacy": true}}` selects the legacy items, and
`"detail": "full"` then says why each is one.

`full` is the one value `detail` takes; anything else is refused. It goes
with whatever selects the items: an `id` or a list of ids under `items`, as
here, which answers those items in full in one call, or any other key of
`items`, `places` and `search`.

A row in full is several times as long as a plain one: about 700 bytes
where the plain one has 250, for the items of a small account, and more for
an item with many modifiers. So an answer in full has **at most 10 rows**
where a plain one has 100, unless `limit` says how many; `left_out` says how
many rows that kept back.

*Changed in 0.21:* the tool `show`, which answered one item in full, is
gone. `items` with the item's `id` under `items` and `"detail": "full"`
answers the same, for one item or for several. Two things differ: a row
without a price has no `price_from` where `show` said `none`, and an id that
no item has is listed under `matched_nothing` where `show` refused the call.

An `id` has two rows in one case: Acquisition can hold an item
in [two places](pricing.md#items-you-moved-in-the-game) until the next refresh
has completed, when the tab it left was deleted in the game. Each row then has
the price in force where that copy lies.

### `searches`

```
acquisition control searches
```

```
{
    "searches": [
        {"current":true,"filters":{},"items":212,"name":"Search 1"},
        {"current":false,"filters":{"acquisition.priced":{"choice":false},"armour_filters.ar":{"min":300},"misc_filters.ilvl":{"min":75},"type_filters.category":{"value":"rings"}},"items":3,"name":"Rings","off":["armour"]}
    ]
}
```

- `searches` has a row for each [search tab](searching.md#search-tabs) of
  the window, in their order there. `name` is the tab's name without the
  number of items behind it, and is what `search` of `items` takes as `tab`.
- `items` is how many of your items match the tab's filters now. The tool
  counts them itself, so a tab has its number here before you have opened it,
  and it is the number `items` answers as `matched` for that tab.
- `current` is `true` for the tab the window shows.
- `filters` is what the tab asks, as Acquisition stores a search: a key for
  each filter that asks something, which is the filter's id, and under it
  the filter's state. A tab that asks nothing has `{}`. `off` is in the row
  when groups of filters are switched off in the tab, and lists them.
  [`search`](#filters-of-your-own-filters) reads this form too, beside the
  shorter one you write yourself, so a tab's search can be given back, as it
  is or with a value changed:

  ```
  acquisition control items '{"search": {"filters": {"acquisition.priced": {"choice": false}, "armour_filters.ar": {"min": 300}, "misc_filters.ilvl": {"min": 80}, "type_filters.category": {"value": "rings"}}, "off": ["armour"]}}'
  ```

  answers what the tab *Rings* above would match from item level 80.

  The [stat filters](mods-and-pseudomods.md#the-stat-filters) of a tab can
  hold a row you added and have not filled, or a group without a row. They
  ask nothing, and are left out. And a tab can ask what `filters` refuses
  when a caller writes it: text typed into the *Type* list that is none of
  its choices, or a stat's name that none of your items and no game data
  has. The row has it as the tab holds it, and `tab` runs the tab as it is;
  given back as `filters` it is refused, and the answer names what there is.
- With `"detail": "full"` a row also has `trade_link`, the tab's search as a
  link of the Path of Exile trade site:

  ```
  acquisition control searches '{"detail": "full"}'
  ```

  ```
  {"current":false,"filters":{…},"items":3,"name":"Rings","off":["armour"],"trade_link":"https://www.pathofexile.com/trade/search/Standard/H4sI…","trade_link_notes":["The site has no filter \"Priced\"."]}
  ```

  It is the link [**Export Trade Link**](trade-links.md#copying-a-search-as-a-trade-site-link)
  copies for the tab, for the league chosen in the list beside that button.
  `trade_link_notes` is in the row when something of the search is not in the
  link, or means something else on the site, and lists it. A session of Path
  of Exile 2 has neither, since the link is of the Path of Exile 1 trade
  site; and no session has them before the game data has loaded.

  *Changed in 0.21:* in version 0.20 every row had its link. A link is some
  hundreds of characters that say again what `filters` says, so it is
  answered where it is asked for: to open the search on the trade site.
  `full` is the one value of `detail`, as it is in
  [`items`](#an-item-in-full-detail), and any other is refused.

The tool does not open a tab, and changes none.

### `open_search`

```
acquisition control open_search '{"name": "Unpriced rings", "search": {"filters": {"category": "Rings", "price": false}}}'
```

```
{
    "notes": [],
    "searches": [
        {"current":true,"filters":{"acquisition.priced":{"choice":false},"type_filters.category":{"value":"rings"}},"items":3,"name":"Unpriced rings"}
    ],
    "tab": "made"
}
```

*New in 0.21.* The tool gives a [search tab](searching.md#search-tabs) of
the window the filters that `search` asks, and shows that tab. You see it
happen: the tab is opened, the item list shows what matches, and the search
form shows the filters, which you can go on editing.

- `name` and `search` must both be given. `name` is the tab's name as
  `searches` lists it, without the number of items behind it, and is exact,
  capitals included.
- **No tab has the name:** a new tab of that name is made after the others,
  as a click on **+** makes one. The answer says `"tab": "made"`.
- **One tab has the name:** its filters are replaced by those asked. The tab
  keeps its name, its place among the tabs and its
  [view](searching.md#the-item-list), *By Tab* or *By Item*. The answer says
  `"tab": "filters replaced"`. **The filters the tab had are gone.**
  Acquisition asks nothing first and keeps them nowhere: `searches` answers
  them beforehand, for whoever may want them back. To leave your tabs as
  they are, a script or an agent gives a name that no tab has.
- **Two or more tabs have the name:** the call is refused and no tab is
  changed, since a name does not say which of them is meant. Rename one of
  them (right-click the tab, **Rename Tab**), or give another name.
- `search` is [what `items` takes](#saying-what-the-items-must-match-search):
  `filters`, with `off` beside it; a trade site link as `trade`; or `tab`,
  the name of another search tab, whose filters are copied as they are now.
  `{}` is a search that asks nothing: the tab then shows every item, and a
  tab that had filters is emptied.
- A search that is not read whole is refused, as `items` refuses it, and
  then no tab is made or changed.
- `searches` in the answer has one row: the row the tool
  [`searches`](#searches) answers for the tab, with the filters as the tab
  now holds them, which is the form Acquisition stores, and, as `items`, how
  many of your items match. It has no
  `trade_link`: `searches` with `"detail": "full"` answers the tab's. `notes` is
  for a search that is a trade site link, and is empty otherwise: a sentence
  for each thing the link asks that the tab does not, where **Import Trade
  Link** shows a message.
- The tab is saved with your other search tabs: it is there at the next
  start.
- Something you typed into the search form a moment before the call, which
  Acquisition had not taken yet, is not lost if it was typed for another
  tab: it is applied to that tab before the other is shown, as when you
  click a tab. Typed for the tab whose filters are replaced, it is replaced
  with them.
- **While you have a dialog or a menu of Acquisition open, the call is
  refused** and no tab is made or changed: the answer names what is open,
  and the call can be made again once you have answered or closed it. The
  open list of a box of the search form counts as a menu. You could not
  click a search tab then either, and a tab that changed or went under the
  dialog that renames it would have the new name land on another.
- The tool takes no `places`. A search tab is over all your stash tabs and
  characters.

### `close_search`

```
acquisition control close_search '{"name": "Unpriced rings"}'
```

```
{
    "closed": "Unpriced rings",
    "shown": "Search 1",
    "tabs": [
        "Search 1",
        "Rings"
    ]
}
```

*New in 0.21.* The tool closes the [search tab](searching.md#search-tabs) of
the window that `name` names, as **Delete Tab** in the tab's menu does. You
see the tab go.

- **The tab is gone for good**, with its filters, its name and its view.
  Acquisition asks nothing first, as it asks nothing when you close a tab
  yourself, and keeps a closed search nowhere. `searches` answers a tab's
  filters beforehand; `open_search` with those filters makes the tab again.
- `name` must be given, and is exact, capitals included. A name that no tab
  has is refused, and the answer names the tabs there are.
- **Two or more tabs have the name:** the call is refused and none is
  closed, since a name does not say which of them is meant. Rename one of
  them, or close it yourself.
- `closed` is the name. `tabs` lists the names of the search tabs the window
  has now, in their order, and `shown` is the one it shows. If the tab that
  was closed was the one shown, the window shows the tab before it.
- **The window always has a search tab.** When the last one is closed, a new
  search that asks nothing takes its place, as when you close the last tab
  yourself. It has the name the **+** tab would have given next, such as
  *Search 2*, and `tabs` and `shown` name it.
- The closed tab is not saved: it is not there at the next start.
- **While you have a dialog or a menu of Acquisition open, the call is
  refused** and no tab is closed, as for `open_search`.

## Saying what the items must match: `search`

`items` and `open_search` take a search in the argument `search`, a JSON
object with one of these keys:

| Key | Value | The items are those that match |
|---|---|---|
| `filters` | what each filter of the [search form](searching.md#the-search-form) asks, under the filter's key | those filters; with `off`, a list of groups, those groups are switched off |
| `trade` | a search link of the Path of Exile 1 trade site, or the last part of one | the search the link holds, as [**Import Trade Link**](trade-links.md#opening-a-trade-site-link) opens it |
| `tab` | the name of a search tab of the window, as `searches` lists it | the filters of that tab, as they are now |

```
acquisition control items '{"search": {"filters": {"item_level": {"min": 75}, "price": false}}, "places": {"type": "QuadStash"}}'
```

answers your items in quad tabs that have item level 75 or more and no price.
A row says these two things as well, so the argument
[`items`](#selecting-items-by-what-their-rows-say-items) asks them in the
same words: `{"items": {"item_level": {"min": 75}, "price": false}}`. The
two differ in this: `items` asks what a row says, exactly, and a search asks
what the search form asks, so a part of a name finds an item and an item
without quality counts as quality 0; and a search is what a search tab can
hold. What only a filter asks, such as a modifier, sockets or a requirement,
takes a search. So does a search tab of the window, a trade site link, and
`open_search`.

- `items` runs the search for this one call, beside the window: no search
  tab is opened, changed or shown, and what you have typed into the search
  form stays as it is. `open_search` puts the search on a search tab.
- A stash tab or character selected that holds no match has no rows; that is
  not a failure. `matched` counts the items that match in the places
  selected.
- One of the three keys is given. A key that is not one of them is refused,
  and the answer names them. Without `search`, or with `{}`, every item
  matches; `open_search` is refused without `search`, and takes `{}`.

### Filters of your own: `filters`

`filters` is a JSON object with a key for each filter that asks something,
and under it what the filter asks.

```
{"search": {"filters": {
    "category": "Rings",
    "item_level": {"min": 75},
    "price": false,
    "mods": {"+#% to Cold Resistance": {"min": 30}}}}}
```

asks for rings of item level 75 or more that have no price and 30 or more
cold resistance. An item matches when it passes every filter, as in the
search form.

- The filters are those of the [search form](searching.md#filters), and a
  filter's key is a word. Where an item's row says what the filter asks, it
  is the row's key (`category`, `item_level`, `corrupted`, `price`);
  otherwise it is the filter's name in words (`required_level`, `sockets`,
  `map_tier`). A search says what a trade link cannot: whether an item has a
  price, which place it is in, whether it is legacy.
- `help` with the topic `filters` lists every filter: its key, its id, its
  kind, and for a list its choices, such as the item types of the *Type*
  list, which it calls `category`. It is a text of about 6,500 characters.

  ```
  acquisition control help '{"topic": "filters"}'
  ```

- What is written under a filter's key follows its kind:

  | Kind | Written | Asks |
  |---|---|---|
  | flag | `true` or `false` | `true` for an item that has it, `false` for one that has not |
  | list | `"Rare"` | one of the list's choices, capitals aside |
  | text | `"dump"` | the text is in what the filter reads, capitals aside |
  | range | `{"min": 1, "max": 2}` | a number within the bounds; either may be left out |
  | sockets | `{"r": 1, "g": 1, "b": 1, "w": 1, "min": 4, "max": 6}` | at least that many sockets of each colour, and that many in all; any of the keys |
  | mods | `{"+# to maximum Life": {"min": 60}, "+#% to Cold Resistance": true}` | the item has every modifier named: within the range, or with `true` at all |

- A modifier is named as the search form names it: its line as the game
  writes it, with `#` for each number, and if you want only one
  [source](mods-and-pseudomods.md#sources) of it, that source and a space
  before it: `+# to maximum Life`, `implicit +# to maximum Life`.
- **The stored form.** Acquisition stores a search in another form, and
  [`searches`](#searches) answers a tab's `filters` in it: each filter under
  its id (`misc_filters.ilvl`, `type_filters.category`, and
  `acquisition.priced` for one that is Acquisition's own), with a flag as
  `{"choice": true}`, a list as `{"value": "Rare"}`, a text as
  `{"query": "dump"}`, and the modifiers as the groups of the
  [stat filters](mods-and-pseudomods.md#the-stat-filters). `filters` reads
  that form too, under a filter's id or its key, so what `searches` answers
  can be given back. A filter is asked once: its key and its id in one
  search are refused.
- What the stat filters ask beyond a range for each modifier is written in
  the stored form, under `mods`: groups of the types `and`, `not`, `if`,
  `count` and `weighted_sum`, each with rows; a row can have `min`, `max`,
  `weight` and `"enabled": false`, a group `min`, `max` and
  `"enabled": false`. This asks for at least one of the two:

  ```
  {"mods": {"groups": [{"type": "count", "min": 1, "rows": [
      {"mod": "+# to maximum Life", "min": 60},
      {"mod": "+#% to Cold Resistance", "min": 30}]}]}}
  ```

- `off` goes beside `filters` and lists groups of filters that are switched
  off, as the check box at a group's heading does: `{"filters": {…}, "off":
  ["weapon"]}`. The groups are `weapon`, `armour`, `sockets`, `requirements`,
  `map` and `misc`.
- It is read in a session of Path of Exile 2 as in one of Path of Exile 1,
  with the item types and modifiers of that game.
- **A search that is not read whole is refused**, so that no call answers
  items for a search other than the one written. The answer says what is
  wrong and names what there is: for a key that no filter has, the filters;
  for a filter written as another kind, how its kind is written; for a
  choice a list does not have, the list's choices; for a modifier that none
  of your items and no game data has, the nearest names; for a group that
  cannot be switched off, the groups.

  ```
  `category` has no choice `helm`: it has `Helmets`
  ```

- `filters` is refused until the game data has loaded, since the item types
  and the modifiers' names come from it.

### A trade site link: `trade`

```
acquisition control items '{"search": {"trade": "https://www.pathofexile.com/trade/search/Standard/H4sI…"}, "places": {"type": "QuadStash"}}'
```

answers your items in quad tabs that match the search of the link.

- A trade link is read as **Import Trade Link** reads it, and nothing is sent
  to the trade site or asked of it. Its league and realm are not read: the
  search runs over your items of the league you have open.
- Not everything a link can ask has a filter in Acquisition, and some things
  are read differently here than on the site;
  [Opening a trade site link](trade-links.md#opening-a-trade-site-link) lists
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
- The last part of a link is its search, compressed. A search written by hand
  and packed the same way is read too, also in the shape the site's own API
  takes one, `{"query": {…}, "sort": {…}}`: the search is then its `query`,
  and a note says that `sort` orders the site's listings. If such a search
  has a key that Acquisition does not read (`filter` for `filters`, `minimum`
  for `min`), the call is refused and the answer names each such key and
  shows how a search is written: without the key it would be another search
  than the one written, and would often match every item. The window's
  **Import Trade Link** opens the rest of such a search and says so in its
  message. To write a search yourself, `filters` is the plainer way.

### A search tab of the window: `tab`

- `tab` takes a name exactly. A name that no search tab has is refused, and
  the answer lists the names there are. A name that two tabs have is refused
  too, since nothing says which is meant: rename one of them, or give the
  filters of the one you mean as `filters`.
- Acquisition takes what you type into the search form after a short pause,
  and a tool that looks does not hurry it: an edit made a moment ago may not
  be in a tab's filters yet, for `tab` here or for a tab's count in
  `searches`.

## Naming stash tabs and characters: `places`

Every tool that takes stash tabs or characters takes them in one argument,
`places`, which is a JSON object. Its keys are the keys of a row that the
tool [`places`](#places) answers: a tab or a character is selected by what
its row says.

```
{"places": {"type": ["QuadStash", "MapStash"], "checked": true}}
```

selects the quad tabs and map tabs that are checked. The keys narrow each
other, and how a key is asked depends on its kind:

| Kind | Written | Selects |
|---|---|---|
| text | `"QuadStash"`, or a list of alternatives, `["QuadStash", "MapStash"]` | the tabs and characters whose row says that text, or one of the list. A text is exact, capitals included |
| number | `{"min": 1, "max": 9}`, with either or both | those whose number is `min` or more and `max` or less |
| flag | `true` or `false` | with `true`, those whose row says `true`; with `false`, every other |
| any key | `true` or `false` | with `true`, those whose row says the key, whatever it says of it; with `false`, those whose row does not. *New in 0.21* |

So `{"folder": true}` selects the tabs that are in a folder, and
`{"folder": false}` those in none, the characters among them, which have no
`folder`. One key is a time, `fetched`, and `true` or `false` is all it
takes: `{"fetched": false}` selects the tabs and characters whose items were
never fetched. The same rule reads the argument
[`items`](#selecting-items-by-what-their-rows-say-items) of the tool
`items`.

### What a row says, and `places` asks

| Key | Of | Kind | What it says |
|---|---|---|---|
| `kind` | both | text | `stash` for a stash tab, `character` for a character. `{"kind": "stash"}` selects every stash tab and no character |
| `id` | both | text | the id the game gives the tab or the character. An id selects one tab or character |
| `name` | both | text | the name of the tab or of the character. Tabs that share a name are all selected, and so is a character of that name |
| `type` | a stash tab | text | the game's own word for the type of tab: `PremiumStash`, `QuadStash`, `MapStash`, `CurrencyStash` and so on |
| `folder` | a stash tab | text | the name of the folder the tab is in. A tab that is in none has no such key |
| `index` | a stash tab | number | the tab's position in the stash as the game counts it, from 0. The window writes one more in front of the tab's name: `#16` for 15 |
| `colour` | a stash tab | text | the tab's colour as the game sends it, in hexadecimal digits: `7c5436`. Mostly six of them; some old tabs have two or four, which stand for the last digits of six. A tab the game sends no colour of has no such key |
| `public` | a stash tab | flag | whether the game's stash list says the tab is public |
| `class` | a character | text | the character's class as the game names it, verbatim: the ascendancy once the character has one (`Necromancer`), and in Path of Exile 2 names such as `Witch3` |
| `level` | a character | number | the character's level |
| `current` | a character | flag | whether the game's character list marks the character as `current` |
| `ruthless` | a character | flag | whether the list marks it as `ruthless`, which only Path of Exile 1 does |
| `expired` | a character | flag | whether the list marks it as `expired`. The window then writes *(expired)* after the character's name; `name` is the name alone |
| `deleted` | a character | flag | whether the list marks it as `deleted`. The game lists such a character, so Acquisition [shows it](searching.md#the-item-list), with *(deleted)* after its name, and it has a row; `name` is the name alone |
| `checked` | both | flag | whether **Refresh checked tabs** fetches it: its check box is ticked, or a price keeps it refreshed |
| `locked` | both | flag | whether it is [always refreshed](pricing.md#tabs-that-are-always-refreshed), whatever its check box says, because it or an item in it has a price; such a tab is `checked` too |
| `items` | both | number | how many items of it Acquisition holds |
| `fetched` | both | time | when its items were fetched from the game, in UTC: `2026-12-30T10:11:12Z`. Acquisition keeps the time with the items, so a row says it after a restart too. The items of a map tab or a unique tab are fetched in several requests, and its row says the oldest of them, so no item under it is older than that. A tab or character whose items were never fetched has no such key, and neither has one where Acquisition has no time for one of those requests: how old its items are is then not known |

A row has no key for what says nothing of the tab or character, and nothing
asked of that key then selects it but `false`. A character has no `type`, so
`{"type": "PremiumStash"}` selects stash tabs only; it has no `index`, so no
bound of one selects it.

A flag that is known is said, as `true` or as `false`. The game sends
`public`, `current`, `ruthless`, `expired` and `deleted` only where they are
true, so a tab or character it sends none of is known to be `false`.
`false` of a flag selects every row that does not say `true`, the rows
without the key among them: `{"public": false}` selects the tabs that are
not public and also the characters, which have no `public`, and
`{"deleted": false}` the characters that are not deleted and also the stash
tabs. Add `{"kind": "stash"}` or `{"kind": "character"}` for the ones
alone.

`class`, `level` and the four flags of a character are what the game's
character list says, and Acquisition keeps them with the list since version
0.21. A character that an earlier version stored has none of the six, and
nothing asked of them selects it but `false`, until the list is fetched
again:
`{"lists_only": true}` of [`refresh`](#refresh) does that. Which classes
are, say, a Ranger's is yours to know: `{"class": ["Ranger", "Deadeye",
"Pathfinder", "Warden"]}`, and one that no character has comes back under
`matched_nothing`.

With `{}` every tab and character is selected, and so they are without
`places` by a tool that looks.
A tool that acts on them, `refresh` or `check`, is refused without `places`;
`refresh` takes `lists_only` in its place, and then fetches no tab's or
character's items.
A list with nothing in it selects nothing. An argument or a key that is
`null` counts as left out, for `places` as for any other argument.

A folder is never selected itself, since no items are kept for a folder, and
it has no row. The tabs in it say its name under `folder`, and that is how
they are meant: `{"folder": "Shop"}`. A folder's name is not the `name` of
its tabs, and its id is not theirs.

The keys of version 0.20, `names`, `types` and `ids`, are no longer read:
write `name`, `type` and `id`. The type `Character` is gone too:
`{"kind": "character"}` selects the characters. And the tool that lists
stash tabs and characters was named `tabs`.

A key that is not one of these, or a value of the wrong kind, is refused, and
the answer names the keys there are and how each is written.
