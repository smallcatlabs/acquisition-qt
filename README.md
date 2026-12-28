# Acquisition

Acquisition is an inventory management tool for [Path of Exile](https://www.pathofexile.com/). It downloads your stash tabs and character inventories so that you can search them offline, price them, and list them for trade. It has been around since 2014.

## What it does

- **Offline search.** Every stash tab and character of a league in one list, with a search form laid out like the official trade site's: the same groups of filters, stat filters with And, Not, If, Count and Weighted Sum v2 groups, and summed "total" pseudomods. Each search is a tab, and your tabs are there again after a restart.
- **Trade site links.** Open a search of the trade site as a search of your own items, and copy a search of yours as a trade site link.
- **Legacy items.** One filter finds the items the game can no longer make, and the tooltip says why each is one.
- **Prices.** Set a price on an item, or on a tab or character for everything in it. Prices you set in the game are read and shown too.
- **Forum shop.** List items for trade in forum shop threads, which the official trade site indexes. This lists items in remove-only tabs and in character inventories, which the trade site does not index otherwise.
- **Local control.** A command line and an MCP server let a script or an AI agent look at the running window and drive it. New in 0.20, from 0.20.0-beta.3 on: see [below](#local-control-a-command-line-and-an-mcp-server).

For Path of Exile 2 Acquisition shows your characters' items only, without stash tabs, prices or a forum shop ([what it covers](docs/user/getting-started.md#path-of-exile-2)); more is planned ([#893](https://github.com/smallcatlabs/acquisition-qt/issues/893)).

Acquisition is neither affiliated with nor endorsed by Grinding Gear Games.

## Download

Setup packages are on [the releases page](https://github.com/smallcatlabs/acquisition-qt/releases). A version marked *Pre-release* there is a beta.

| Package | Runs on |
|---|---|
| Windows installer | Windows 10 version 1809 or later, 64-bit |
| macOS DMG | macOS 15 or later, on a Mac with Apple silicon |
| Linux AppImage | Ubuntu 24.04, Debian 13, or newer, on x86_64 |

## User guide

The [user guide](docs/user/README.md) covers logging in, searching and filters, stat filters and pseudomods, trade site links, pricing, forum shops, currency tracking, local control, and troubleshooting. **Help → User guide (online)** in the application opens it.

The guide describes the newest version, betas included, and marks what a version added as *New in 0.20*.

## Local control: a command line and an MCP server

*New in 0.20.* While Acquisition is running, another program on your computer can ask its window what it holds and tell it what to do. `acquisition control` is that for a command you type or script:

```
acquisition control status
acquisition control items '{"places": {"names": ["Sale 1"]}}'
```

`acquisition mcp` serves the same tools to an AI agent's client, as a [Model Context Protocol](https://modelcontextprotocol.io/) server on its standard input and output:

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

| Tool | What it does |
|---|---|
| `status` | Says who is logged in, what the status bar says, and how the last refresh ended |
| `tabs` | Lists your stash tabs and characters |
| `items`, `show` | List your items, all of them or those a search matches, and show one in full |
| `searches` | Lists the window's search tabs, each with its search as a trade site link |
| `refresh`, `check`, `menu` | Refresh tabs and characters, tick or clear their refresh check boxes, and trigger the refresh entries of the **Tabs** menu |
| `help` | Says a tool or an argument in full |

- It is off until you tick **Settings → Allow local control**, and works only while Acquisition is running and you are logged in.
- Only programs that run as you, on this computer, can reach it. Acquisition opens no network port.
- What a tool answers is read by whoever called it. If that is an AI agent, your account name, your items and their prices go to the agent's model, and so to its provider. No tool answers with your login token, your POESESSID or a line of the log.
- No tool posts your forum shop or touches the POESESSID. A refresh a tool starts ends as any refresh does, though: with **Shop → Automatically update shop** ticked, it posts your shop if it has changed.

[Local control](docs/user/local-control.md) in the user guide has the setup for each system and every tool.

## Command line

```
acquisition [--data-dir <path>] [--log-level <level>]
acquisition --check-tls
acquisition control [<tool> [<arguments>]] [--data-dir <path>]
acquisition mcp [--data-dir <path>]
```

- `--data-dir <path>`: the directory Acquisition keeps its data in. The default is `%localappdata%\acquisition` on Windows, `~/Library/Application Support/acquisition` on macOS and `~/.local/share/acquisition` on Linux.
- `--log-level <level>`: how much the log holds, for this start only. The levels are `TRACE`, `DEBUG`, `INFO`, `WARN`, `ERROR`, `FATAL` and `OFF`, in capitals or not. Without the option the level is the one chosen under **Settings → Logging**, which is `INFO` until you change it (`DEBUG` in a debug build).
- `--check-tls`: print the TLS backends Acquisition finds and exit without starting. The exit status is 1 when none of them supports SSL.
- `control`, `mcp`: call the Acquisition that is running; see [Local control](#local-control-a-command-line-and-an-mcp-server). `acquisition control` alone prints the tools.
- `--help`, `--version`: show the options, or the version, and exit.

## Building Acquisition

Acquisition is written in C++23 with the Qt 6 widget toolkit and builds with CMake. [BUILD.md](BUILD.md) has the build, test and packaging guidance, and [CONTRIBUTING.md](CONTRIBUTING.md) says how pull requests work.

## The Rust implementation

A Rust implementation of Acquisition is developed separately at [smallcatlabs/acquisition](https://github.com/smallcatlabs/acquisition): a daemon with a CLI and an MCP server of its own first, and a GUI to follow (see [ADR 0003](docs/adr/0003-rewrite-vs-evolve.md)). The two share a name and no code. `acquisition control` and `acquisition mcp` as described here belong to this application and drive its window; the Rust daemon is another program with other tools.

This repository is the Qt application, maintained and released indefinitely.

## Privacy

Acquisition keeps your data on your computer, and its developer runs no server that it talks to. It reports its own crashes to the developer through [Sentry](https://sentry.io) unless you switch that off: in the Windows installer, on the login window under **Show Advanced Options**, or with `acquisition --report-crashes off`. The [privacy policy](PRIVACY.md) says everything that is sent, to whom, and how to stop it.

## Reporting issues

If Acquisition does something wrong, [report a bug](https://github.com/smallcatlabs/acquisition-qt/issues/new/choose): the form asks for your version, your system and your `log.txt`. Ideas and questions are welcome in [Discussions](https://github.com/smallcatlabs/acquisition-qt/discussions), and a security problem goes to private reporting ([SECURITY.md](SECURITY.md)).

You can also contact me on Discord as gerwaric.

## History and licence

Ilya Zhuravlev released the first version of Acquisition in 2014; [CONTRIBUTORS.md](CONTRIBUTORS.md) has the history since and everyone who has contributed.

Acquisition is free software under the GNU General Public License, version 3 or later ([LICENSE](LICENSE)). The licences of the libraries and assets it ships with are in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
