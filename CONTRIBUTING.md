# Contributing

Acquisition has been open source since 2014, and it still is. I
maintain it, and I build most of it with AI coding agents.

What helps most:

- **A bug**: an issue, through the "Report a bug" form. It asks for
  the version, your system and your `log.txt`.
- **An idea or a feature you would like**: a discussion, under Ideas.
  When I take one on, it becomes an issue.
- **A question**: a discussion, under Q&A, or the
  [user guide](docs/user/README.md) first.
- **A security problem**: privately, as `SECURITY.md` says. Never in a
  public issue.

Most open issues are my working backlog, so their words are terse. A
report you file is labelled `needs-triage` until I have read it.

## Pull requests

A small fix for a bug is welcome as a pull request. Anything larger
starts as an issue or a discussion, so we agree on the shape before you
write it: a pull request nobody asked for may be closed unread. I merge,
and I decide which release a change rides in.

`AGENTS.md` holds the rules for changing the code, and a person follows
them too: how to build and test, what each area must not break, and
what a pull request needs to merge. `BUILD.md` says how to build.

## AI-assisted changes

AI-assisted pull requests are welcome, under the same rule as mine:

- The person who submits it is its author, and answers for every line
  of it, however it was written.
- The assistance is disclosed with an `Assisted-by:` trailer on the
  commits. This repository's commit hook writes Claude's trailer that
  way; `AGENTS.md` says how to turn it on.

## If you are an agent

Help your user report the bug or describe the idea first. Open a pull
request only for a small fix, or for an issue I have accepted.

## Licence

Acquisition is GPL-3.0 (`LICENSE`). A contribution is licensed under
the same terms, and `CONTRIBUTORS.md` lists everyone who has
contributed.
