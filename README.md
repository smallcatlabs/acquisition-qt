# Acquisition

Acquisition is an inventory management tool for [Path of Exile](https://www.pathofexile.com/). It downloads your stash tabs and character inventories so that you can search them offline, price them, and list them for trade. It has been around since 2014.

## What it does

- **Offline search.** Every stash tab and character of a league in one list, with a search form laid out like the official trade site's: the same groups of filters, stat filters with And, Not, If, Count and Weighted Sum v2 groups, and summed "total" pseudomods. Each search is a search tab of its own, and your search tabs are there again after a restart.
- **Trade site links.** Open a search of the trade site as a search of your own items, and copy a search of yours as a trade site link.
- **Legacy items.** One filter finds the items the game can no longer make, and the tooltip says why each is one.
- **Prices.** Set a price on an item, or on a tab or character for everything in it. Prices you set in the game are read and shown too.
- **Forum shop.** List items for trade in forum shop threads, which the official trade site indexes. This lists items in remove-only tabs and in character inventories, which the trade site does not index otherwise.
- **Local control.** A command line and an MCP server let a script or an AI agent look at the running window and drive it: see [below](#for-scripts-and-ai-agents-local-control).

For Path of Exile 2 Acquisition shows your characters' items only, without stash tabs, prices or a forum shop ([what it covers](docs/user/getting-started.md#path-of-exile-2)); more is planned ([#893](https://github.com/smallcatlabs/acquisition-qt/issues/893)).

Acquisition is neither affiliated with nor endorsed by Grinding Gear Games.

## Quick start

1. **Download** the file for your system ([below](#download)) and install or run it.
2. **Sign in.** Click **Authenticate**. Your browser opens Path of Exile's own page, where you approve Acquisition: it never sees your password, and may only read your account name, your leagues, your stash tabs and your characters. Back in Acquisition, pick your league and click **Login**.
3. **Refresh.** The window is empty at first. Choose **Tabs → Refresh all tabs**. Path of Exile limits how fast an application may ask, so a large account takes some minutes; while Acquisition waits, the button at the bottom right says *Rate limited for N seconds*, which is normal.
4. **Search.** Your stash tabs and characters are in the list as closed rows. Type part of an item's name into **Name**, or open a row.
5. **Price**, if you sell: select an item, or a stash tab for everything in it, and set the price in the boxes under the list.

[Quick start](docs/user/quick-start.md) in the user guide has the same steps with more on each.

## Download

Take the newest version on [the releases page](https://github.com/smallcatlabs/acquisition-qt/releases): its files are under **Assets**. A version marked *Pre-release* is a beta.

| System | File | Then |
|---|---|---|
| Windows 10 version 1809 or later, 64-bit | `acquisition_setup_<version>.exe` | Run it. The installer is not signed yet, so Windows may say *Windows protected your PC*: choose **More info**, then **Run anyway**. Acquisition is then in the Start menu |
| macOS 15 or later, on a Mac with Apple silicon | `Acquisition_<version>_arm64.dmg` | Open it and drag Acquisition to *Applications*. macOS asks once whether to open an application that was downloaded from the Internet |
| Linux on x86_64: Ubuntu 24.04, Debian 13, or newer | `acquisition-<version>-x86_64.AppImage` | Make the file executable (`chmod +x`, or its properties in the file manager), then run it |

Crash reports to the developer are on until you switch them off, which the Windows installer offers: see [Privacy](#privacy).

## User guide

The [user guide](docs/user/README.md) covers logging in, refreshing, searching and filters, stat filters and pseudomods, trade site links, legacy items, pricing, forum shops, currency tracking, local control, your data, and troubleshooting. **Help → User guide (online)** in the application opens it.

The guide describes the newest version, betas included, and marks what a version added as *New in 0.20*.

## Privacy

Acquisition keeps your data on your computer, and its developer runs no server that it talks to. It reports its own crashes to the developer through [Sentry](https://sentry.io) unless you switch that off: in the Windows installer, on the login window under **Show Advanced Options**, or with `acquisition --report-crashes off`. The [privacy policy](PRIVACY.md) says everything that is sent, to whom, and how to stop it.

## Reporting issues

If Acquisition does something wrong, [report a bug](https://github.com/smallcatlabs/acquisition-qt/issues/new/choose): the form asks for your version, your system and your `log.txt`. Ideas and questions are welcome in [Discussions](https://github.com/smallcatlabs/acquisition-qt/discussions), and a security problem goes to private reporting ([SECURITY.md](SECURITY.md)).

You can also contact me on Discord as gerwaric.

## For scripts and AI agents: local control

*New in 0.20.* While Acquisition is running, another program on your computer can ask its window what it holds and tell it what to do: list your stash tabs, find items as a search does, start a refresh. `acquisition control <tool>` is that for a command you type or script, and `acquisition mcp` serves the same tools to an AI agent's client as a [Model Context Protocol](https://modelcontextprotocol.io/) server:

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

- It is off until you tick **Settings → Allow local control**, and works only while Acquisition is running and you are logged in.
- Only programs that run as you, on this computer, can reach it. Acquisition opens no network port.
- What a tool answers is read by whoever called it. If that is an AI agent, your account name, your items and their prices go to the agent's model, and so to its provider. No tool answers with your login token, your POESESSID or a line of the log.
- No tool posts your forum shop or touches the POESESSID. A refresh a tool starts ends as any refresh does, though: with **Shop → Automatically update shop** ticked, it posts your shop if it has changed.

[Local control](docs/user/local-control.md) in the user guide has the setup, step by step, and every tool. [For AI agents](docs/user/agents.md) is a page written for the agent itself. The other options of the command line are in [Getting started](docs/user/getting-started.md#command-line).

## Building Acquisition

Acquisition is written in C++23 with the Qt 6 widget toolkit and builds with CMake. [BUILD.md](BUILD.md) has the build, test and packaging guidance, and [CONTRIBUTING.md](CONTRIBUTING.md) says how pull requests work.

## The Rust implementation

A Rust implementation of Acquisition is developed separately at [smallcatlabs/acquisition](https://github.com/smallcatlabs/acquisition): a daemon with a CLI and an MCP server of its own first, and a GUI to follow (see [ADR 0003](docs/adr/0003-rewrite-vs-evolve.md)). The two share a name and no code. `acquisition control` and `acquisition mcp` as described here belong to this application and drive its window; the Rust daemon is another program with other tools.

This repository is the Qt application, maintained and released indefinitely.

## History and licence

Ilya Zhuravlev released the first version of Acquisition in 2014; [CONTRIBUTORS.md](CONTRIBUTORS.md) has the history since and everyone who has contributed.

Acquisition is free software under the GNU General Public License, version 3 or later ([LICENSE](LICENSE)). The licences of the libraries and assets it ships with are in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
