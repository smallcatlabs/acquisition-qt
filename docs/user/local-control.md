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
answer, which holds your account name, goes to the agent's model and so to
its provider. No tool answers with your login token, your POESESSID or a line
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
    "last_refresh": "clean",
    "league": "Standard",
    "realm": "pc",
    "refresh_running": false,
    "status": "Ready: Received 12 stash tabs"
}
```

`acquisition control` alone lists the tools. A tool's arguments, where it
takes any, follow it as one JSON object. If Acquisition was started with
`--data-dir`, give the command the same option.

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

## The tools

| Tool | Kind | What it answers |
|---|---|---|
| `status` | looks | who is logged in (account, realm, league), what the status bar says, whether a refresh is running, and how the last refresh of this run ended: `clean`, `completed, <n> skipped`, `failed`, or `none` |
