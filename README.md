# Acquisition

Acquisition is an inventory management tool for [Path of Exile](https://www.pathofexile.com/) that has been around for over a decade:

- You can download all of your stash tabs and character inventories for offline search.

- You can list items for trade using forum shop threads, which are indexed by the official trade site. This allows you to list items in remove-only tabs as well as character inventories, which are not otherwise indexed on the official trade site.

Acquisition can run on Windows, macOS, Linux.

Acquisition works with Path of Exile 1. For Path of Exile 2 it shows your characters' items only, without stash tabs, prices or a forum shop ([what it covers](docs/user/getting-started.md#path-of-exile-2)); more is planned ([#492](https://github.com/smallcatlabs/acquisition-qt/issues/492)).

Acquisition is being reimplemented in Rust at [smallcatlabs/acquisition](https://github.com/smallcatlabs/acquisition): a daemon, a CLI and an MCP server first, with a GUI to follow (see [ADR 0003](docs/adr/0003-rewrite-vs-evolve.md)). This repository is the Qt application, maintained and released indefinitely.

You can download setup packages from [the releases page](https://github.com/smallcatlabs/acquisition-qt/releases).

## User guide

The [user guide](docs/user/README.md) covers logging in, searching and filters, mods and pseudomods, pricing, forum shops, currency tracking, and troubleshooting. It is also reachable from the **Help** menu inside the application.

## Building Acquisition

Acquisition is written in C++ and uses the Qt widget toolkit. It was originally a qmake project, but has been migrated to cmake.

See [BUILD.md](BUILD.md) for more detailed build and release packaging guidance.

## Command line

`acquisition [--data-dir <path>] [--log-level <level>] [--check-tls]`

`--data-dir <path>`:
	Set the path where Acquisition should save its data.
	The default on Windows is `%localappdata%\acquisition`.
	The default on macOS is `~/Library/Application Support/acquisition`.
	The default on Linux is `~/.local/share/acquisition`.

`--log-level <level>`:
	Controls the amount of detail in the log.
	Options are `TRACE`, `DEBUG`, `INFO`, `WARN`, `ERROR`, `FATAL`, and `OFF`.
	This option is case-insensitive.
	The default level for release builds is `INFO`.
	The default level for debug builds is `DEBUG`.

`--check-tls`:
	Print the TLS backends Acquisition finds and exit without starting.
	The exit status is 1 when none of them supports SSL.

## Reporting issues

If Acquisition does something wrong, [report a bug](https://github.com/smallcatlabs/acquisition-qt/issues/new/choose): the form asks for your version, your system and your `log.txt`. Ideas and questions are welcome in [Discussions](https://github.com/smallcatlabs/acquisition-qt/discussions), and a security problem goes to private reporting ([SECURITY.md](SECURITY.md)). [CONTRIBUTING.md](CONTRIBUTING.md) says how pull requests work.

You can also contact me on Discord as gerwaric.
